param(
    [string]$Compiler = 'C:/msys64/mingw64/bin/gcc.exe'
)

$ErrorActionPreference = 'Stop'
$testDir = $PSScriptRoot
$outputDir = Join-Path $testDir '.build'
$smokeExe = Join-Path $outputDir 'test_smoke.exe'
$logicSource = Join-Path $testDir '../../components/bringup_logic/bringup_logic.c'
$logicInclude = Join-Path $testDir '../../components/bringup_logic/include'
$logicObject = Join-Path $outputDir 'bringup_logic.o'

if (-not (Test-Path -LiteralPath $Compiler)) {
    throw "Host C compiler not found: $Compiler"
}
$env:PATH = "$(Split-Path -Parent $Compiler);$env:PATH"
New-Item -ItemType Directory -Path $outputDir -Force | Out-Null
Write-Output "HOST_COMPILER=$Compiler"
$version = & $Compiler -dumpfullversion
if ($LASTEXITCODE -ne 0) { throw 'Host compiler could not run' }
Write-Output "HOST_COMPILER_VERSION=$version"
& $Compiler -std=c11 -Wall -Wextra -Werror (Join-Path $testDir 'test_smoke.c') -o $smokeExe
if ($LASTEXITCODE -ne 0) { throw 'Host smoke compilation failed' }
& $smokeExe
if ($LASTEXITCODE -ne 0) { throw 'Host smoke execution failed' }
& $Compiler -std=c11 -Wall -Wextra -Werror -I $logicInclude -c $logicSource -o $logicObject
if ($LASTEXITCODE -ne 0) { throw 'Host logic compilation failed' }
Write-Output 'HOST_LOGIC_COMPILE PASS'
& $Compiler -std=c11 -Wall -Wextra -Werror -I $logicInclude -I (Join-Path $testDir '../../main') `
    (Join-Path $testDir 'test_startup_faults.c') $logicSource `
    -o (Join-Path $outputDir 'test_startup_faults.exe')
if ($LASTEXITCODE -ne 0) { throw 'Startup fault test compilation failed' }
& (Join-Path $outputDir 'test_startup_faults.exe')
if ($LASTEXITCODE -ne 0) { throw 'Startup fault test failed' }
foreach ($testName in @('recovery_logic', 'deadline_decision')) {
    $testExe = Join-Path $outputDir "test_$testName.exe"
    & $Compiler -std=c11 -Wall -Wextra -Werror -I $logicInclude -I (Join-Path $testDir '../../main') `
        (Join-Path $testDir "test_$testName.c") $logicSource -o $testExe
    if ($LASTEXITCODE -ne 0) { throw "$testName compilation failed" }
    & $testExe
    if ($LASTEXITCODE -ne 0) { throw "$testName assertions failed" }
}
$alertSource = Join-Path $testDir '../../components/alert_logic/alert_logic.c'
$alertInclude = Join-Path $testDir '../../components/alert_logic/include'
$alertExe = Join-Path $outputDir 'test_alert_logic.exe'
& $Compiler -std=c11 -Wall -Wextra -Werror -I $alertInclude (Join-Path $testDir 'test_alert_logic.c') $alertSource -o $alertExe
if ($LASTEXITCODE -ne 0) { throw 'alert_logic test compilation failed' }
& $alertExe
if ($LASTEXITCODE -ne 0) { throw 'alert_logic assertions failed' }
$eyeSource = Join-Path $testDir '../../components/eye_decision/eye_decision.c'
$eyeInclude = Join-Path $testDir '../../components/eye_decision/include'
$eyeExe = Join-Path $outputDir 'test_eye_decision.exe'
& $Compiler -std=c11 -Wall -Wextra -Werror -I $eyeInclude (Join-Path $testDir 'test_eye_decision.c') $eyeSource -o $eyeExe
if ($LASTEXITCODE -ne 0) { throw 'eye_decision test compilation failed' }
& $eyeExe
if ($LASTEXITCODE -ne 0) { throw 'eye_decision assertions failed' }
$postureSource = Join-Path $testDir '../../components/posture_gate/posture_gate.c'
$postureInclude = Join-Path $testDir '../../components/posture_gate/include'
$postureExe = Join-Path $outputDir 'test_posture_gate.exe'
& $Compiler -std=c11 -Wall -Wextra -Werror -I $postureInclude (Join-Path $testDir 'test_posture_gate.c') $postureSource -lm -o $postureExe
if ($LASTEXITCODE -ne 0) { throw 'posture_gate test compilation failed' }
& $postureExe
if ($LASTEXITCODE -ne 0) { throw 'posture_gate assertions failed' }
$yawnDir = Join-Path $testDir '../../components/yawn_detect'
$yawnExe = Join-Path $outputDir 'test_yawn_detect.exe'
& $Compiler -std=c11 -Wall -Wextra -Werror -I (Join-Path $yawnDir 'include') (Join-Path $testDir 'test_yawn_detect.c') (Join-Path $yawnDir 'yawn_detect.c') -o $yawnExe
if ($LASTEXITCODE -ne 0) { throw 'yawn_detect test compilation failed' }
& $yawnExe
if ($LASTEXITCODE -ne 0) { throw 'yawn_detect assertions failed' }

$buttonDir = Join-Path $testDir '../../components/button_logic'
$buttonExe = Join-Path $outputDir 'test_button_logic.exe'
& $Compiler -std=c11 -Wall -Wextra -Werror -I (Join-Path $buttonDir 'include') (Join-Path $testDir 'test_button_logic.c') (Join-Path $buttonDir 'button_logic.c') -o $buttonExe
if ($LASTEXITCODE -ne 0) { throw 'button_logic test compilation failed' }
& $buttonExe
if ($LASTEXITCODE -ne 0) { throw 'button_logic assertions failed' }
$tripDir = Join-Path $testDir '../../components/trip_log'
$tripExe = Join-Path $outputDir 'test_trip_log.exe'
& $Compiler -std=c11 -Wall -Wextra -Werror -I (Join-Path $tripDir 'include') (Join-Path $testDir 'test_trip_log.c') (Join-Path $tripDir 'trip_log.c') -o $tripExe
if ($LASTEXITCODE -ne 0) { throw 'trip_log test compilation failed' }
& $tripExe
if ($LASTEXITCODE -ne 0) { throw 'trip_log assertions failed' }
$viewDir = Join-Path $testDir '../../components/view_frame'
$viewExe = Join-Path $outputDir 'test_view_frame.exe'
& $Compiler -std=c11 -Wall -Wextra -Werror -I (Join-Path $viewDir 'include') (Join-Path $testDir 'test_view_frame.c') (Join-Path $viewDir 'view_frame.c') -lm -o $viewExe
if ($LASTEXITCODE -ne 0) { throw 'view_frame test compilation failed' }
& $viewExe
if ($LASTEXITCODE -ne 0) { throw 'view_frame assertions failed' }
$drowsySource = Join-Path $testDir '../../components/drowsy_monitor/drowsy_monitor.c'
$drowsyInclude = Join-Path $testDir '../../components/drowsy_monitor/include'
$drowsyExe = Join-Path $outputDir 'test_drowsy_monitor.exe'
& $Compiler -std=c11 -Wall -Wextra -Werror -I $drowsyInclude (Join-Path $testDir 'test_drowsy_monitor.c') $drowsySource -o $drowsyExe
if ($LASTEXITCODE -ne 0) { throw 'drowsy_monitor test compilation failed' }
& $drowsyExe
if ($LASTEXITCODE -ne 0) { throw 'drowsy_monitor assertions failed' }
$calibSource = Join-Path $testDir '../../components/eye_calib/eye_calib.c'
$calibInclude = Join-Path $testDir '../../components/eye_calib/include'
$calibExe = Join-Path $outputDir 'test_eye_calib.exe'
& $Compiler -std=c11 -Wall -Wextra -Werror -I $calibInclude -I $postureInclude (Join-Path $testDir 'test_eye_calib.c') $calibSource $postureSource -lm -o $calibExe
if ($LASTEXITCODE -ne 0) { throw 'eye_calib test compilation failed' }
& $calibExe
if ($LASTEXITCODE -ne 0) { throw 'eye_calib assertions failed' }
$autoSource = Join-Path $testDir '../../components/eye_calib/eye_auto.c'
$autoExe = Join-Path $outputDir 'test_eye_auto.exe'
& $Compiler -std=c11 -Wall -Wextra -Werror -I $calibInclude -I $postureInclude (Join-Path $testDir 'test_eye_auto.c') $autoSource -lm -o $autoExe
if ($LASTEXITCODE -ne 0) { throw 'eye_auto test compilation failed' }
& $autoExe
if ($LASTEXITCODE -ne 0) { throw 'eye_auto assertions failed' }
# the whole chain: real detect_service.c + decision components + alert state machine, faked edges
$rootDir = Join-Path $testDir '../..'
$chain = 'alert_logic', 'eye_decision', 'eye_calib', 'posture_gate', 'drowsy_monitor', 'yawn_detect'
$chainArgs = @('-std=c11', '-Wall', '-Wextra', '-Werror', '-I', (Join-Path $testDir 'fakes'), '-I', (Join-Path $rootDir 'main'),
               '-I', (Join-Path $rootDir 'components/board_io/include'), '-I', (Join-Path $rootDir 'components/face_eye/include'),
               '-I', (Join-Path $rootDir 'components/trip_log/include'))
foreach ($m in $chain) { $chainArgs += @('-I', (Join-Path $rootDir "components/$m/include")) }
$chainArgs += @((Join-Path $testDir 'test_detect_service.c'), (Join-Path $rootDir 'main/detect_service.c'))
foreach ($m in $chain) { $chainArgs += (Join-Path $rootDir "components/$m/$m.c") }
$chainArgs += $autoSource
$chainExe = Join-Path $outputDir 'test_detect_service.exe'
& $Compiler @chainArgs -lm -o $chainExe
if ($LASTEXITCODE -ne 0) { throw 'detect_service test compilation failed' }
& $chainExe
if ($LASTEXITCODE -ne 0) { throw 'detect_service assertions failed' }
