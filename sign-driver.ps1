$ErrorActionPreference='Stop'
$log = "$env:TEMP\sign_driver.log"
try { Start-Transcript -Path $log -Force | Out-Null } catch {}
try {
# Resolve the project root from this script's own location so the helper keeps
# working when the tree is moved, renamed or copied to another machine.
# (It previously hard-coded the original author's Desktop path.)
$root = if ($PSScriptRoot) { $PSScriptRoot } else { (Get-Location).Path }
$subject = 'CN=NvpwrControl Test Driver 2026'

# 1) Test code-signing certificate. An explicit code-signing EKU is required:
#    signtool refuses certificates that do not carry it, even when the private
#    key is present (a reused certificate from an older setup hit exactly that).
$cert = Get-ChildItem Cert:\CurrentUser\My |
    Where-Object { $_.Subject -eq $subject -and $_.HasPrivateKey } |
    Sort-Object NotAfter -Descending | Select-Object -First 1
if(-not $cert){
    $cert = New-SelfSignedCertificate -Subject $subject `
        -CertStoreLocation Cert:\CurrentUser\My -KeyUsage DigitalSignature `
        -KeyExportPolicy Exportable -NotAfter (Get-Date).AddYears(5) -HashAlgorithm SHA256 `
        -Type CodeSigningCert `
        -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3')
    Write-Output "Created certificate: $($cert.Thumbprint)"
} else {
    Write-Output "Reusing certificate: $($cert.Thumbprint)"
}
Write-Output ("  Subject : {0}" -f $cert.Subject)
Write-Output ("  NotAfter: {0}" -f $cert.NotAfter)
Write-Output ("  EKU     : {0}" -f (($cert.EnhancedKeyUsageList | ForEach-Object { $_.FriendlyName }) -join ', '))

# 2) Keep certificate setup separate from a published release.
$cer = Join-Path $root 'artifacts\signing\NvpwrTest.cer'
New-Item -ItemType Directory -Force -Path (Join-Path $root 'artifacts\signing') | Out-Null
Export-Certificate -Cert $cert -FilePath $cer -Force | Out-Null
Write-Output "Exported: $cer"

# 3) Trust it machine-wide. This is what makes TESTSIGNING accept the driver.
Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null
Write-Output "Imported into LocalMachine\Root and LocalMachine\TrustedPublisher"

# A post-build signature would invalidate manifest.json and the ZIP.
# Rebuild all three components using the existing test identity.
& (Join-Path $root 'build.ps1') -Signing Required
if ($LASTEXITCODE -ne 0) { throw "Build failed: $LASTEXITCODE" }
Write-Output "SIGNING DONE"
} catch {
    Write-Output "SIGNING FAILED: $($_.Exception.Message)"
    Write-Output $_.ScriptStackTrace
    try { Stop-Transcript | Out-Null } catch {}
    exit 1
}
try { Stop-Transcript | Out-Null } catch {}