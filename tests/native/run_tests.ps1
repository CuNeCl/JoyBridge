# JoyBridge Native 测试构建与运行脚本（需要 PowerShell 7 / pwsh，以正确读取 UTF-8 中文）
# 用法:
#   pwsh -File tests/native/run_tests.ps1            # 构建 x86_64 并在已连接设备/模拟器上运行（adb 需 root/su）
#   pwsh -File tests/native/run_tests.ps1 -BuildOnly  # 仅交叉编译
param(
    [string]$Abi = "x86_64",
    [switch]$BuildOnly
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$sdk = if ($env:ANDROID_HOME) { $env:ANDROID_HOME } else { Join-Path $env:LOCALAPPDATA "Android\Sdk" }
$cmake = Join-Path $sdk "cmake\3.22.1\bin\cmake.exe"
$ninja = Join-Path $sdk "cmake\3.22.1\bin\ninja.exe"
$ndk = Join-Path $sdk "ndk\27.0.12077973"
$buildDir = Join-Path $repoRoot "build-native\tests-$Abi"

if (-not (Test-Path $cmake)) { Write-Error "未找到 CMake: $cmake（请安装 SDK cmake;3.22.1）" }
if (-not (Test-Path $ndk)) { Write-Error "未找到 NDK: $ndk" }

& $cmake -S $PSScriptRoot -B $buildDir -G Ninja `
    "-DCMAKE_MAKE_PROGRAM=$ninja" `
    "-DCMAKE_TOOLCHAIN_FILE=$ndk\build\cmake\android.toolchain.cmake" `
    "-DANDROID_ABI=$Abi" `
    "-DANDROID_PLATFORM=android-26" `
    "-DANDROID_STL=c++_static"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& $cmake --build $buildDir
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
if ($BuildOnly) {
    Write-Output "构建完成: $buildDir"
    exit 0
}

$tests = @(
    "test_axis_normalizer",
    "test_state_manager",
    "test_mapping_engine",
    "test_config",
    "test_input_translator",
    "test_protocol",
    "test_ipc_integration",
    "test_device_uinput_integration",
    "test_controller_group",
    "test_grab_manager",
    "test_exclusive_state",
    "test_grab_rollback",
    "test_exclusive_isolation",
    "test_android_keys",
    "test_heartbeat_lease"
)

adb shell "mkdir -p /data/local/tmp/joybridge-tests" | Out-Null
$failed = 0
foreach ($test in $tests) {
    $local = Join-Path $buildDir $test
    adb push $local "/data/local/tmp/joybridge-tests/$test" 2>$null | Out-Null
    $output = adb shell "su -c 'chmod 755 /data/local/tmp/joybridge-tests/$test; /data/local/tmp/joybridge-tests/$test 2>&1'"
    $code = $LASTEXITCODE
    $summary = ($output | Select-String -Pattern "tests, .* checks" | Select-Object -Last 1)
    if ($code -eq 0) {
        Write-Output "PASS  $test  $summary"
    } else {
        $failed++
        Write-Output "FAIL  $test  exit=$code"
        $output | Select-Object -Last 20 | ForEach-Object { Write-Output "      $_" }
    }
}
if ($failed -gt 0) {
    Write-Output "$failed 个测试程序失败"
    exit 1
}
Write-Output "全部 Native 测试通过"
exit 0
