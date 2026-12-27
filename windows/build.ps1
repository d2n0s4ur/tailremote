[CmdletBinding()]
param(
    [ValidateSet('x64')][string]$Architecture='x64',
    [string]$Version='2.0.0',
    [string]$Cache=(Join-Path $env:LOCALAPPDATA 'TailRemoteBuild'),
    [switch]$Tests,
    [switch]$UnitTests,
    [switch]$HttpTests,
    [switch]$Viewer
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
New-Item -ItemType Directory -Force $Cache | Out-Null
$Cache=(Resolve-Path $Cache).Path

& "$root/tailrtc/scripts/build_mbedtls_min.ps1" -Architecture $Architecture | Out-Host

$webview2=''
if($Viewer){
    $webview2Version='1.0.4443.33'
    $webview2Hash='a570cb0767db31c525040c4f889aa32cedbd71ff92d5fc2e0e98b85f9530d44b'
    $webview2="$Cache/webview2-$webview2Version"
    if(!(Test-Path -LiteralPath "$webview2/build/native/include/WebView2.h")){
        $package="$Cache/webview2-$webview2Version.zip"
        Invoke-WebRequest -UseBasicParsing "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/$webview2Version/microsoft.web.webview2.$webview2Version.nupkg" -OutFile $package
        if((Get-FileHash -LiteralPath $package -Algorithm SHA256).Hash -ne $webview2Hash){
            Remove-Item -LiteralPath $package -Force
            throw 'WebView2 package SHA-256 mismatch'
        }
        Expand-Archive -LiteralPath $package -DestinationPath $webview2 -Force
        Remove-Item -LiteralPath $package -Force
    }
    $webview2=$webview2 -replace '\\','/'
}

$build="$Cache/build-$Architecture"
$platform='x64'
$buildUnitTests=if($Tests -or $UnitTests){'ON'}else{'OFF'}
$buildHttpTests=if($HttpTests){'ON'}else{'OFF'}
& cmake -S "$root/windows" -B $build -A $platform `
    "-DTAILREMOTE_BUILD_TESTS=$buildUnitTests" `
    "-DTAILREMOTE_HTTP_TESTS=$buildHttpTests" `
    "-DPEERSEAT_WEBVIEW2_DIR=$webview2" `
    "-DTAILREMOTE_VERSION=$Version" | Out-Host
if($LASTEXITCODE -ne 0){throw 'CMake configure failed'}
& cmake --build $build --config Release --parallel | Out-Host
if($LASTEXITCODE -ne 0){throw 'Windows build failed'}
$out="$build/Release"
foreach($doc in @('LICENSE','THIRD_PARTY_LICENSES.md')){
    $docPath=Join-Path $root $doc
    if(Test-Path -LiteralPath $docPath){Copy-Item -LiteralPath $docPath -Destination $out -Force}
}
Write-Output $out
