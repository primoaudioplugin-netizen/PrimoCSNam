<#
.SYNOPSIS
  Signs PrimoCSNam Windows artefacts with Authenticode (signtool).

.PARAMETER ArtefactRoot
  Root containing Standalone\PrimoCSNam.exe and VST3\PrimoCSNam.vst3.
  Default: out\release\PrimoCSNam_artefacts\Release

.PARAMETER Thumbprint
  SHA1 thumbprint of the code-signing certificate in the user/machine store.
  Alternatively set env CERT_SUBJECT (subject CN to select by) — thumbprint wins.

.EXAMPLE
  $env:CERT_THUMBPRINT = "AB12..."
  .\Installer\sign-windows.ps1

.NOTES
  Requires the Windows SDK signtool.exe. A production build needs an OV/EV
  code-signing certificate from a public CA; a self-signed certificate also
  works for local pipeline testing (signature valid, chain untrusted).
#>
[CmdletBinding()]
param(
    [string]$ArtefactRoot = "out\release\PrimoCSNam_artefacts\Release",
    [string]$Thumbprint = $env:CERT_THUMBPRINT,
    [string]$TimestampUrl = "http://timestamp.digicert.com"
)

$ErrorActionPreference = "Stop"

if (-not $Thumbprint -and $env:CERT_SUBJECT) {
    $cert = Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -like "*$env:CERT_SUBJECT*" } | Select-Object -First 1
    if (-not $cert) { throw "Certificate with subject like '$env:CERT_SUBJECT' not found in Cert:\CurrentUser\My" }
    $Thumbprint = $cert.Thumbprint
}
if (-not $Thumbprint) { throw "Provide -Thumbprint or env CERT_THUMBPRINT / CERT_SUBJECT" }

$signtool = $env:SIGNTOOL_PATH
if (-not $signtool) {
    $candidate = Get-ChildItem "C:\Program Files (x86)\Windows Kits\10\bin\*\x64\signtool.exe" | Sort-Object FullName | Select-Object -Last 1
    if (-not $candidate) { throw "signtool.exe not found; set SIGNTOOL_PATH" }
    $signtool = $candidate.FullName
}
Write-Host "signtool: $signtool"
Write-Host "thumbprint: $Thumbprint"

$targets = @(
    (Join-Path $ArtefactRoot "Standalone\PrimoCSNam.exe"),
    (Join-Path $ArtefactRoot "VST3\PrimoCSNam.vst3\Contents\x86_64-win\PrimoCSNam.vst3")
)
foreach ($t in $targets) {
    if (-not (Test-Path $t)) { throw "Artefact not found: $t" }
    Write-Host "Signing $t"
    & $signtool sign /fd SHA256 /sha1 $Thumbprint /tr $TimestampUrl /td SHA256 $t
    if ($LASTEXITCODE -ne 0) { throw "signtool failed ($LASTEXITCODE) for $t" }
    $sig = Get-AuthenticodeSignature $t
    Write-Host "  status: $($sig.Status)  signer: $($sig.SigningCertificate.Subject)"
}
Write-Host "Done."
