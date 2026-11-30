/// \file main.cpp
/// \brief Spike S3 prototype verifying AsmJit integration, host SIMD detection,
///        and runtime x86-64 & AArch64 JIT code emission.
#include <asmjit/core.h>
#include <asmjit/a64.h>
#include <asmjit/x86.h>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <span>
#include <string_view>
#include <vector>

/// \brief Converts an AsmJit target architecture enum to a human-readable label.
/// \param arch Target instruction set architecture reported by AsmJit.
/// \return Display label for the architecture.
std::string_view arch_to_string(asmjit::Arch arch)
{
    switch (arch)
    {
    case asmjit::Arch::kX86:
        return "x86 (32-bit)";
    case asmjit::Arch::kX64:
        return "x86-64";
    case asmjit::Arch::kARM:
        return "ARM (32-bit)";
    case asmjit::Arch::kAArch64:
        return "AArch64";
    default:
        return "Other/Unknown";
    }
}

/// \brief Converts an AsmJit operating system platform enum to a display label.
/// \param platform Target operating system platform reported by AsmJit.
/// \return Display label for the platform.
std::string_view platform_to_string(asmjit::Platform platform)
{
    switch (platform)
    {
    case asmjit::Platform::kWindows:
        return "Windows";
    case asmjit::Platform::kLinux:
        return "Linux";
    case asmjit::Platform::kOSX:
        return "macOS";
    default:
        return "Other/Unknown";
    }
}

/// \brief Converts an AsmJit platform ABI enum to a display label.
/// \param abi Calling-convention ABI reported by AsmJit.
/// \return Display label for the ABI.
std::string_view abi_to_string(asmjit::PlatformABI abi)
{
    switch (abi)
    {
    case asmjit::PlatformABI::kMSVC:
        return "MSVC";
    case asmjit::PlatformABI::kGNU:
        return "GNU";
    case asmjit::PlatformABI::kDarwin:
        return "Darwin";
    default:
        return "Other/Unknown";
    }
}

/// \brief Pairs a SIMD extension display label with its runtime support flag.
struct FeatureEntry
{
    std::string_view name;
    bool supported;
};

/// \brief Function-pointer signature for JIT-compiled FP32 vector_add kernels.
using FnVectorAdd = void (*)(const float *a, const float *b, float *out, std::size_t n);

/// \brief Emits a minimal x86-64 JIT function returning 42 and verifies execution.
/// \return True if the JIT-compiled function executes and returns 42; false otherwise.
bool run_stage1_smoke_test()
{

    using namespace asmjit::x86;

    using FnReturn42 = int (*)();

    asmjit::JitRuntime rt;
    asmjit::CodeHolder code;
    code.init(rt.environment(), rt.cpu_features());

    Assembler assembler(&code);
    assembler.mov(asmjit::x86::eax, 42);
    assembler.ret();

    FnReturn42 fn = nullptr;

    asmjit::Error err = rt.add(&fn, &code);
    if (err != asmjit::Error::kOk || fn == nullptr)
    {
        std::cerr << "Stage 1 JIT failed: " << asmjit::stringify_error(err) << '\n';
        return false;
    }

    int result = fn();

    rt.release(fn);

    std::cout << "\n--- Stage 1: JIT Smoke Test ---" << '\n';
    std::cout << "JIT return value : " << result << " (expected 42)" << '\n';

    return result == 42;
}

/// \brief Emits an x86-64 JIT function adding two 32-bit integers using the host OS ABI.
/// \return True if all ABI argument-passing test cases produce the expected sum; false otherwise.
bool run_stage2_calling_convention()
{
    using namespace asmjit::x86;

    using FnAddI32 = int (*)(int, int);

    asmjit::JitRuntime rt;
    asmjit::CodeHolder code;
    code.init(rt.environment(), rt.cpu_features());

    Assembler assembler(&code);

#if defined(_WIN32)
    Gp arg0 = ecx;
    Gp arg1 = edx;
#else
    Gp arg0 = edi;
    Gp arg1 = esi;
#endif

    assembler.mov(eax, arg0);
    assembler.add(eax, arg1);
    assembler.ret();

    FnAddI32 fn = nullptr;

    asmjit::Error err = rt.add(&fn, &code);
    if (err != asmjit::Error::kOk || fn == nullptr)
    {
        std::cerr << "Stage 2 JIT failed: " << asmjit::stringify_error(err) << '\n';
        return false;
    }

    int sum1 = fn(17, 25);
    int sum2 = fn(-10, 4);
    int sum3 = fn(0, 0);

    rt.release(fn);

    bool ok = (sum1 == 42) && (sum2 == -6) && (sum3 == 0);

    std::cout << "\n--- Stage 2: ABI Argument Passing ---" << '\n';
    std::cout << "add_i32(17, 25)  : " << sum1 << " (expected 42)" << '\n';
    std::cout << "add_i32(-10, 4)  : " << sum2 << " (expected -6)" << '\n';
    std::cout << "add_i32(0, 0)    : " << sum3 << " (expected 0)" << '\n';

    return ok;
}

/// \brief Holds the four 64-bit ABI argument registers for vector_add(a, b, out, n).
struct X64VectorAddArgs
{
    asmjit::x86::Gp a;
    asmjit::x86::Gp b;
    asmjit::x86::Gp out;
    asmjit::x86::Gp n;
};

/// \brief Returns the host OS ABI registers for the four vector_add arguments.
/// \return Struct mapping a, b, out, and n to MSVC x64 or System V AMD64 registers.
X64VectorAddArgs host_x64_vector_add_args()
{
    using namespace asmjit::x86;

#if defined(_WIN32)
    return X64VectorAddArgs{
        .a = rcx,
        .b = rdx,
        .out = r8,
        .n = r9};
#else
    return X64VectorAddArgs{
        .a = rdi,
        .b = rsi,
        .out = rdx,
        .n = rcx};
#endif
}

/// \brief Verifies a JIT-compiled FP32 vector_add kernel against a scalar C++ reference
///        across a list of vector lengths.
/// \param fn Function pointer to the compiled vector_add kernel.
/// \param sizes Slice of element counts to test.
/// \return True if every element for every tested size matches within 1e-6f; false otherwise.
bool verify_vector_add(FnVectorAdd fn, std::span<const std::size_t> sizes)
{
    for (std::size_t n : sizes)
    {
        std::vector<float> a(n);
        std::vector<float> b(n);
        std::vector<float> out(n + 4, -999.0f);

        for (std::size_t i = 0; i < n; ++i)
        {
            a[i] = static_cast<float>(i) * 0.5f + 1.0f;
            b[i] = static_cast<float>(i) * -0.25f + 2.0f;
        }

        fn(a.data(), b.data(), out.data(), n);

        for (std::size_t i = 0; i < n; ++i)
        {
            float expected = a[i] + b[i];
            if (std::fabs(out[i] - expected) > 1e-6f)
            {
                return false;
            }
        }
        for (std::size_t c = 0; c < 4; ++c)
        {
            if (std::fabs(out[n + c] - (-999.0f)) > 1e-6f)
            {
                return false;
            }
        }
    }

    return true;
}

/// \brief Emits a scalar x86-64 FP32 vector_add JIT kernel and verifies it across edge sizes.
/// \return True if all test sizes (n = 0, 1, 7, 1024) match the C++ reference; false otherwise.
bool run_stage3_scalar_vector_add()
{
    using namespace asmjit::x86;

    asmjit::JitRuntime rt;
    asmjit::CodeHolder code;
    code.init(rt.environment(), rt.cpu_features());

    Assembler assembler(&code);

    X64VectorAddArgs args = host_x64_vector_add_args();

    asmjit::Label loop_label = assembler.new_label();
    asmjit::Label done_label = assembler.new_label();

    assembler.xor_(eax, eax);
    assembler.cmp(rax, args.n);
    assembler.jae(done_label);

    assembler.bind(loop_label);
    assembler.movss(xmm0, dword_ptr(args.a, rax, 2));
    assembler.addss(xmm0, dword_ptr(args.b, rax, 2));
    assembler.movss(dword_ptr(args.out, rax, 2), xmm0);
    assembler.inc(rax);
    assembler.cmp(rax, args.n);
    assembler.jb(loop_label);

    assembler.bind(done_label);
    assembler.ret();

    FnVectorAdd fn = nullptr;

    asmjit::Error err = rt.add(&fn, &code);
    if (err != asmjit::Error::kOk || fn == nullptr)
    {
        std::cerr << "Stage 3 JIT failed: " << asmjit::stringify_error(err) << '\n';
        return false;
    }

    constexpr std::array<std::size_t, 4> sizes = {0, 1, 7, 1024};

    bool all_ok = verify_vector_add(fn, sizes);

    rt.release(fn);

    std::cout << "\n--- Stage 3: Scalar FP32 vector_add ---" << '\n';
    std::cout << "Verified sizes (0, 1, 7, 1024) : " << (all_ok ? "PASS" : "FAIL") << '\n';

    return all_ok;
}

/// \brief Emits an AVX2-vectorized FP32 vector_add JIT kernel with scalar tail handling
///        behind a runtime CPU feature check and verifies accuracy across edge sizes.
/// \return True if AVX2 is unsupported (skipped) or all test cases match the reference; false on failure.
bool run_stage4_avx2_vector_add()
{
    std::cout << "\n--- Stage 4: AVX2 FP32 vector_add ---" << '\n';

    const asmjit::CpuInfo &cpu = asmjit::CpuInfo::host();
    if (!cpu.features().x86().has_avx2())
    {
        std::cout << "Skipped (host CPU does not report AVX2)" << '\n';
        return true;
    }

    using namespace asmjit::x86;

    asmjit::JitRuntime rt;
    asmjit::CodeHolder code;
    code.init(rt.environment(), rt.cpu_features());

    Assembler assembler(&code);

    X64VectorAddArgs args = host_x64_vector_add_args();

    asmjit::Label vec_loop = assembler.new_label();
    asmjit::Label tail_check = assembler.new_label();
    asmjit::Label tail_loop = assembler.new_label();
    asmjit::Label done_label = assembler.new_label();

    assembler.xor_(eax, eax);
    assembler.mov(r10, args.n);
    assembler.and_(r10, -8);

    assembler.cmp(rax, r10);
    assembler.jae(tail_check);

    assembler.bind(vec_loop);
    assembler.vmovups(ymm0, ymmword_ptr(args.a, rax, 2));
    assembler.vaddps(ymm0, ymm0, ymmword_ptr(args.b, rax, 2));
    assembler.vmovups(ymmword_ptr(args.out, rax, 2), ymm0);
    assembler.add(rax, 8);
    assembler.cmp(rax, r10);
    assembler.jb(vec_loop);

    assembler.bind(tail_check);
    assembler.cmp(rax, args.n);
    assembler.jae(done_label);

    assembler.bind(tail_loop);
    assembler.vmovss(xmm0, dword_ptr(args.a, rax, 2));
    assembler.vaddss(xmm0, xmm0, dword_ptr(args.b, rax, 2));
    assembler.vmovss(dword_ptr(args.out, rax, 2), xmm0);
    assembler.inc(rax);
    assembler.cmp(rax, args.n);
    assembler.jb(tail_loop);

    assembler.bind(done_label);
    assembler.vzeroupper();
    assembler.ret();

    FnVectorAdd fn = nullptr;

    asmjit::Error err = rt.add(&fn, &code);
    if (err != asmjit::Error::kOk || fn == nullptr)
    {
        std::cerr << "Stage 4 JIT failed: " << asmjit::stringify_error(err) << '\n';
        return false;
    }

    constexpr std::array<std::size_t, 8> sizes = {0, 1, 7, 8, 9, 15, 16, 1029};

    bool all_ok = verify_vector_add(fn, sizes);

    if (all_ok)
    {
        std::vector<float> a(20, 1.5f);
        std::vector<float> b(20, 2.25f);
        std::vector<float> out(20, -999.0f);

        fn(a.data() + 1, b.data() + 1, out.data() + 1, 17);

        for (std::size_t i = 0; i < 17; ++i)
        {
            if (std::fabs(out[i + 1] - 3.75f) > 1e-6f)
            {
                all_ok = false;
                break;
            }
        }

        if (std::fabs(out[0] - (-999.0f)) > 1e-6f)
        {
            all_ok = false;
        }
        if (std::fabs(out[18] - (-999.0f)) > 1e-6f || std::fabs(out[19] - (-999.0f)) > 1e-6f)
        {
            all_ok = false;
        }
    }

    rt.release(fn);

    std::cout << "Verified sizes & unaligned slice : " << (all_ok ? "PASS" : "FAIL") << '\n';

    return all_ok;
}

/// \brief Emits an AAPCS64 scalar FP32 vector_add loop into the provided AArch64 CodeHolder.
/// \param code Target CodeHolder initialized for AArch64.
void emit_a64_scalar_vector_add(asmjit::CodeHolder &code)
{
    using namespace ::asmjit::a64;

    Assembler assembler(&code);

    asmjit::Label loop_label = assembler.new_label();
    asmjit::Label done_label = assembler.new_label();

    assembler.mov(x9, 0);
    assembler.cmp(x9, x3);
    assembler.b_hs(done_label);

    assembler.bind(loop_label);
    assembler.ldr(s0, ptr(x0, x9, lsl(2)));
    assembler.ldr(s1, ptr(x1, x9, lsl(2)));
    assembler.fadd(s0, s0, s1);
    assembler.str(s0, ptr(x2, x9, lsl(2)));
    assembler.add(x9, x9, 1);
    assembler.cmp(x9, x3);
    assembler.b_lo(loop_label);

    assembler.bind(done_label);
    assembler.ret(x30);
}

/// \brief Verifies AArch64 JIT emission (and live execution when running on AArch64 / QEMU).
/// \return True if AArch64 code emission (and execution on AArch64 targets) succeeds; false otherwise.
bool run_stage5_aarch64_vector_add()
{
    std::cout << "\n--- Stage 5: AArch64 FP32 vector_add ---" << '\n';

#if defined(__aarch64__) || defined(_M_ARM64)

    asmjit::JitRuntime rt;
    asmjit::CodeHolder code;
    code.init(rt.environment(), rt.cpu_features());
    emit_a64_scalar_vector_add(code);

    FnVectorAdd fn = nullptr;

    asmjit::Error err = rt.add(&fn, &code);
    if (err != asmjit::Error::kOk || fn == nullptr)
    {
        std::cerr << "Stage 5 AArch64 JIT execution unavailable: " << asmjit::stringify_error(err) << '\n';
        return false;
    }

    constexpr std::array<std::size_t, 4> sizes = {0, 1, 7, 1024};

    bool all_ok = verify_vector_add(fn, sizes);

    rt.release(fn);
    std::cout << "AArch64 live execution (0, 1, 7, 1024) : " << (all_ok ? "PASS" : "FAIL") << '\n';

    return all_ok;
#else
    asmjit::Environment a64_env(asmjit::Arch::kAArch64);
    asmjit::CodeHolder code;

    asmjit::Error err = code.init(a64_env);
    if (err != asmjit::Error::kOk)
    {
        std::cerr << "Stage 5 CodeHolder init failed: " << asmjit::stringify_error(err) << '\n';
        return false;
    }

    emit_a64_scalar_vector_add(code);

    err = code.flatten();
    if (err != asmjit::Error::kOk)
    {
        std::cerr << "Stage 5 flatten failed: " << asmjit::stringify_error(err) << '\n';
        return false;
    }

    const asmjit::Section *text = code.section_by_id(0);
    const std::size_t byte_size = text->buffer_size();
    const std::size_t inst_count = byte_size / 4;
    const std::uint8_t *bytes = text->data();

    std::cout << "Emitted AArch64 instructions : " << inst_count << " (expected 11)\n";

    for (std::size_t i = 0; i < inst_count; ++i)
    {
        std::uint32_t word = static_cast<std::uint32_t>(bytes[i * 4 + 0]) | (static_cast<std::uint32_t>(bytes[i * 4 + 1]) << 8) | (static_cast<std::uint32_t>(bytes[i * 4 + 2]) << 16) | (static_cast<std::uint32_t>(bytes[i * 4 + 3]) << 24);

        std::cout << "  [" << std::setw(2) << std::setfill(' ') << i << "] 0x"
                  << std::hex << std::setw(8) << std::setfill('0') << word
                  << std::dec << '\n';
    }

    return inst_count == 11;
#endif
}

/// \brief Entry point for the Spike S3 AsmJit host probe and JIT verification harness.
/// \return Zero when all enabled spike stages pass; non-zero on failure.
int main()
{
    constexpr std::uint32_t ver = ASMJIT_LIBRARY_VERSION;
    constexpr std::uint32_t major = (ver >> 16) & 0xFFu;
    constexpr std::uint32_t minor = (ver >> 8) & 0xFFu;
    constexpr std::uint32_t patch = ver & 0xFFu;

    std::cout << "=== Outrunner Spike S3: AsmJit Host Probe ===" << '\n';
    std::cout << "AsmJit version : " << major << "." << minor << "." << patch << '\n';

    asmjit::Environment env = asmjit::Environment::host();

    std::cout << "\n---Host Environment ---" << '\n';
    std::cout << "Architecture   : " << arch_to_string(env.arch()) << '\n';
    std::cout << "Platform       : " << platform_to_string(env.platform()) << '\n';
    std::cout << "Platform ABI   : " << abi_to_string(env.platform_abi()) << '\n';
    std::cout << "Register width : " << (env.register_size() * 8) << "-bit" << '\n';

    auto &cpu = asmjit::CpuInfo::host();

    std::cout << "\n---Host CPU Info ---" << '\n';
    std::cout << "Detected       : " << (cpu.was_detected() ? "yes" : "no") << '\n';
    std::cout << "Vendor         : " << cpu.vendor() << '\n';
    std::cout << "Brand          : " << cpu.brand() << '\n';
    std::cout << "HW threads     : " << cpu.hw_thread_count() << '\n';
    std::cout << "Family / Model : " << cpu.family_id() << " / " << cpu.model_id() << '\n';

    if (env.is_family_x86())
    {
        auto &x86 = cpu.features().x86();
        std::array<FeatureEntry, 8> features =
            {{{"SSE2", x86.has_sse2()},
              {"SSE4.2", x86.has_sse4_2()},
              {"AVX", x86.has_avx()},
              {"AVX2", x86.has_avx2()},
              {"FMA", x86.has_fma()},
              {"AVX-512F", x86.has_avx512_f()},
              {"AVX-512BW", x86.has_avx512_bw()},
              {"AVX-512VL", x86.has_avx512_vl()}}};

        std::cout << "\n--- x86 SIMD Features ---" << '\n';

        for (const auto &entry : features)
        {
            std::cout << " " << entry.name << " : " << (entry.supported ? "yes" : "no") << '\n';
        }
    }

    bool ok = true;
    if (env.is_family_x86())
    {
        ok = run_stage1_smoke_test() && run_stage2_calling_convention() && run_stage3_scalar_vector_add() && run_stage4_avx2_vector_add();
    }
    ok = ok && run_stage5_aarch64_vector_add();

    return ok ? 0 : 1;
}