# RetroAchievements sign-in for Final Fantasy Mystic Quest Recomp.
#
# Usage: run "RetroAchievements Sign-In.cmd" in the game folder. It asks for
# your retroachievements.org user name and password, signs in once over HTTPS
# and keeps only your user name and the sign-in token RetroAchievements sends
# back, in retroachievements.token beside the game. The game reads that file
# when it starts. Your password is never written anywhere or shown.
# Run with -SignOut (or "RetroAchievements Sign-In.cmd /signout") to delete
# the token file.
#
# The request is the one the game's own client (rcheevos) makes to sign in:
# POST https://retroachievements.org/dorequest.php, r=login2&u=<user>&p=<password>.
#
# Windows PowerShell 5.1 or later. Nothing outside this game folder is changed.
param([switch]$SignOut)
$ErrorActionPreference = 'Stop'

$Game = $PSScriptRoot
# The release zip also carries this script beside its setup program. The game
# that setup builds is build\ below it, so use that one, and stop if it is not
# built yet rather than leave files where the game never looks.
if (Test-Path -LiteralPath (Join-Path $Game 'SOURCE_REVISIONS')) {
    $Built = Join-Path $Game 'build'
    if (-not (Test-Path -LiteralPath (Join-Path $Built 'FinalFantasyMysticQuestSNESRecomp.exe'))) {
        Write-Host 'The game is not built yet. Start FinalFantasyMysticQuestSNESRecomp.exe in this'
        Write-Host 'folder, pick your ROM and choose Generate & rebuild, then run this again.'
        exit 1
    }
    $Game = $Built
}
$TokenFile = Join-Path $Game 'retroachievements.token'
$Endpoint  = 'https://retroachievements.org/dorequest.php'
# Filled in by the build (CMakeLists.txt); "0" when run from the source tree.
$Version   = '@FFMQ_RA_VERSION@'
if ($Version -notmatch '^[A-Za-z0-9._-]+$') { $Version = '0' }
# No account or machine details: the product, its version and the OS, as the
# game itself sends (FinalFantasyMysticQuestRecomp/<version> (Windows) rcheevos/...).
$UserAgent = "FinalFantasyMysticQuestRecomp/$Version (Windows) SignIn"

# User names and tokens are plain ASCII on RetroAchievements; anything that
# could break the two-line token file is refused.
function Test-SafeValue([string]$Value) {
    return $Value -and $Value.Length -lt 64 -and $Value -cmatch '^[\x21-\x7E]+$'
}

# The stored user name, or $null when there is no usable token file.
function Get-SignedInUser {
    if (-not (Test-Path -LiteralPath $TokenFile)) { return $null }
    $lines = [IO.File]::ReadAllText($TokenFile).Replace("`r`n", "`n").Split("`n")
    if ($lines.Length -ge 2 -and (Test-SafeValue $lines[0]) -and (Test-SafeValue $lines[1])) { return $lines[0] }
    return $null
}

# user, newline, token, newline: what the game reads. Written whole or not at all.
function Write-Token([string]$User, [string]$Token) {
    if (-not (Test-SafeValue $User) -or -not (Test-SafeValue $Token)) {
        throw 'RetroAchievements returned an account name this script cannot store.'
    }
    $temp = "$TokenFile.$([guid]::NewGuid().ToString('N')).tmp"
    try {
        [IO.File]::WriteAllText($temp, "$User`n$Token`n", [Text.Encoding]::ASCII)
        if (Test-Path -LiteralPath $TokenFile) { [IO.File]::Delete($TokenFile) }
        [IO.File]::Move($temp, $TokenFile)
    } finally {
        if (Test-Path -LiteralPath $temp) { [IO.File]::Delete($temp) }
    }
}

# Reads a login2 answer: @{ Ok; User; Token; Message }. Never sees the password.
function Read-LoginReply([string]$Body, [int]$Status) {
    try { $reply = $Body | ConvertFrom-Json } catch { $reply = $null }
    if ($reply -isnot [Management.Automation.PSCustomObject]) {
        return @{ Ok = $false; Message = "RetroAchievements sent an unexpected reply (HTTP $Status)." }
    }
    if ($reply.Success -eq $true -and $reply.User -is [string] -and $reply.Token -is [string]) {
        if ((Test-SafeValue $reply.User) -and (Test-SafeValue $reply.Token)) {
            return @{ Ok = $true; User = $reply.User; Token = $reply.Token; Message = "Signed in as $($reply.User)." }
        }
        return @{ Ok = $false; Message = 'RetroAchievements returned an account name this script cannot store.' }
    }
    if ($reply.Error -is [string] -and $reply.Error.Length -gt 0) { return @{ Ok = $false; Message = $reply.Error } }
    return @{ Ok = $false; Message = "Sign-in failed (HTTP $Status)." }
}

# Signs in with r=login2. The password lives in memory only for this request.
function Invoke-SignIn([string]$User, [Security.SecureString]$Password) {
    Add-Type -AssemblyName System.Net.Http
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $bstr = [IntPtr]::Zero
    $client = $null
    $form = $null
    try {
        $client = New-Object System.Net.Http.HttpClient
        $client.Timeout = [TimeSpan]::FromSeconds(30)
        [void]$client.DefaultRequestHeaders.UserAgent.TryParseAdd($UserAgent)
        $fields = New-Object 'System.Collections.Generic.List[System.Collections.Generic.KeyValuePair[string,string]]'
        $fields.Add((New-Object 'System.Collections.Generic.KeyValuePair[string,string]' -ArgumentList 'r', 'login2'))
        $fields.Add((New-Object 'System.Collections.Generic.KeyValuePair[string,string]' -ArgumentList 'u', $User))
        $bstr = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($Password)
        $fields.Add((New-Object 'System.Collections.Generic.KeyValuePair[string,string]' -ArgumentList 'p', [Runtime.InteropServices.Marshal]::PtrToStringBSTR($bstr)))
        $form = New-Object System.Net.Http.FormUrlEncodedContent -ArgumentList (, $fields)
        $fields.Clear()
        $response = $client.PostAsync($Endpoint, $form).GetAwaiter().GetResult()
        $body = $response.Content.ReadAsStringAsync().GetAwaiter().GetResult()
        return Read-LoginReply $body ([int]$response.StatusCode)
    } catch {
        return @{ Ok = $false; Message = 'Could not reach RetroAchievements. Check your connection and try again.' }
    } finally {
        if ($bstr -ne [IntPtr]::Zero) { [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($bstr) }
        if ($form) { $form.Dispose() }
        if ($client) { $client.Dispose() }
    }
}

# Tests dot-source this file for the functions above; nothing below runs then.
if ($MyInvocation.InvocationName -eq '.') { return }

Write-Host 'RetroAchievements for Final Fantasy Mystic Quest (Casual mode)'
Write-Host ''

$current = Get-SignedInUser
if ($SignOut) {
    if (Test-Path -LiteralPath $TokenFile) {
        Remove-Item -LiteralPath $TokenFile -Force
        Write-Host 'Signed out: retroachievements.token was deleted.'
    } else {
        Write-Host 'Not signed in; there was nothing to delete.'
    }
    exit 0
}

if ($current) {
    Write-Host "Signed in as $current."
    $choice = Read-Host 'Type S to sign out, N to sign in again (or as someone else), or press Enter to leave it'
    if ($choice -match '^\s*[Ss]') {
        Remove-Item -LiteralPath $TokenFile -Force
        Write-Host 'Signed out: retroachievements.token was deleted.'
        exit 0
    }
    if ($choice -notmatch '^\s*[Nn]') { exit 0 }
}

Write-Host 'Sign in with your retroachievements.org account. No account yet? Make one at'
Write-Host 'https://retroachievements.org/createaccount.php'
Write-Host 'Your password is sent once, over HTTPS, to retroachievements.org and is never saved.'
Write-Host ''
$user = (Read-Host 'User name').Trim()
if (-not $user) { Write-Host 'No user name entered; nothing changed.'; exit 1 }
$password = Read-Host 'Password' -AsSecureString
if ($password.Length -eq 0) { Write-Host 'No password entered; nothing changed.'; exit 1 }

Write-Host 'Signing in...'
$result = Invoke-SignIn $user $password
$password.Dispose()
if (-not $result.Ok) {
    Write-Host "Not signed in: $($result.Message)"
    exit 1
}
Write-Token $result.User $result.Token
Write-Host $result.Message
Write-Host 'Start the game as usual: it signs in by itself and shows your progress when it starts.'

$config = Join-Path $Game 'config.ini'
if ((Test-Path -LiteralPath $config) -and ([IO.File]::ReadAllText($config) -match '(?im)^\s*RetroAchievements\s*=\s*(0|false|no|off)\s*$')) {
    Write-Host ''
    Write-Host 'Note: config.ini has "RetroAchievements = 0", which keeps achievements off.'
    Write-Host 'Change it to "RetroAchievements = 1" (under [General]) to use them.'
}
exit 0
