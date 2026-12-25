# Import an FFMQ MSU-1 music pack into this game folder.
#
# Usage: drop a pack's .zip, .rar or .7z, its extracted folder, or its .pcm files onto
# "Import Music Pack.cmd" (or run that file and pick them). The tracks are
# copied into music\ as ffmq_msu1-<N>.pcm, every file is checked, and the
# "Replacement music" mod is switched on. Songs the pack does not cover keep
# the original music. Run again with another pack to replace it; run with
# -Remove to delete the imported tracks and switch the mod off.
#
# Windows PowerShell 5.1 or later. Nothing is downloaded; nothing outside
# this game folder is changed, apart from a temporary folder for unpacking a .rar or .7z.
param(
    [switch]$Remove,
    [Parameter(ValueFromRemainingArguments = $true)][string[]]$Paths
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem

$Game = $PSScriptRoot
# The release zip also carries this script beside its setup program. The game
# that setup builds is build\ below it, so use that one, and stop if it is not
# built yet rather than leave files where the game never looks.
if (Test-Path -LiteralPath (Join-Path $Game 'SOURCE_REVISIONS')) {
    $Built = Join-Path $Game 'build'
    if (-not (Test-Path -LiteralPath (Join-Path $Built 'FinalFantasyMysticQuestSNESRecomp.exe'))) {
        Write-Host 'The game is not built yet. Open final-fantasy-mystic-quest.Companion.exe in this'
        Write-Host 'folder, pick your ROM on the Game page and press Run setup, then run this again.'
        exit 1
    }
    $Game = $Built
}
$Music = Join-Path $Game 'music'
$State = Join-Path $Game 'mods\preloaded\state.toml'

# Song names from Conn's track map (MSU-1 track N = the game's song id N).
$Songs = @{
    1 = 'Battle 1'; 2 = 'Battle 2'; 3 = 'Battle 3'; 4 = 'Victory'; 5 = 'World map';
    6 = 'Fossil Labyrinth'; 7 = 'Ice dungeon'; 8 = 'Lava Dome'; 9 = "Pazuzu's Tower";
    10 = 'Waterfall and dungeons'; 11 = 'Middle tower'; 12 = 'Doom Castle'; 13 = 'Forest';
    14 = "Phoebe's cutscene"; 15 = 'Foresta (town)'; 16 = 'Foresta (town, 2)'; 17 = 'Faeria town';
    18 = 'Windaria town'; 19 = "Rock 'n' Roll"; 20 = 'Rock theme'; 21 = 'Party member joins (no loop)';
    22 = 'Party defeated'; 23 = 'Hurry up'; 24 = 'Title screen'; 25 = 'Ending'; 26 = 'Crystal restored'
}
$TrackPattern = '-(\d+)\.pcm$'

function Write-Step([string]$Text) { Write-Host $Text }

function Set-MusicFeature([bool]$On) {
    $dir = Split-Path -Parent $State
    if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
    $text = if (Test-Path -LiteralPath $State) { [IO.File]::ReadAllText($State) } else { "format_version = 1`n" }
    $value = if ($On) { 'true' } else { 'false' }
    $feature = '(?ms)(\[\[feature\]\]\s*\r?\npackage_id = "ffmq\.music"\s*\r?\nid = "tracks"\s*\r?\nenabled = )(true|false)'
    if ($text -match $feature) {
        $text = [regex]::Replace($text, $feature, "`${1}$value")
    } elseif ($On) {
        if ($text -notmatch '(?m)^id = "ffmq\.music"') {
            $text = $text.TrimEnd() + "`n`n[[package]]`nid = `"ffmq.music`"`nversion = `"1.0.0`"`n"
        }
        $text = $text.TrimEnd() + "`n`n[[feature]]`npackage_id = `"ffmq.music`"`nid = `"tracks`"`nenabled = true`n"
    }
    [IO.File]::WriteAllText($State, $text, (New-Object Text.UTF8Encoding $false))
}

function Test-Pcm([byte[]]$Head) {
    return $Head.Length -ge 8 -and [Text.Encoding]::ASCII.GetString($Head, 0, 4) -eq 'MSU1'
}

if ($Remove) {
    if (Test-Path -LiteralPath $Music) { Get-ChildItem -LiteralPath $Music -Filter *.pcm | Remove-Item -Force }
    Set-MusicFeature $false
    Write-Step 'Imported music removed; the original music plays again.'
    return
}

if (-not $Paths -or $Paths.Count -eq 0) {
    Add-Type -AssemblyName System.Windows.Forms
    $dlg = New-Object Windows.Forms.OpenFileDialog
    $dlg.Title = 'Pick the music pack (.zip, .rar or .7z) or its .pcm files'
    $dlg.Filter = 'MSU-1 music pack (*.zip;*.rar;*.7z;*.pcm)|*.zip;*.rar;*.7z;*.pcm'
    $dlg.Multiselect = $true
    if ($dlg.ShowDialog() -ne 'OK') { Write-Step 'Nothing picked; no changes made.'; return }
    $Paths = $dlg.FileNames
}

# Collect candidate tracks: Track, Name, Prefix, and either File or Entry.
function New-Track([string]$Name, [string]$File, $Entry) {
    if ($Name -notmatch $TrackPattern) { return $null }
    $track = [int]$Matches[1]
    $prefix = [regex]::Replace($Name, $TrackPattern, '')
    return [pscustomobject]@{ Track = $track; Name = $Name; Prefix = $prefix; File = $File; Entry = $Entry }
}
function Open-Track($t) {
    if ($t.Entry) { return $t.Entry.Open() }
    return [IO.File]::OpenRead($t.File)
}

# .rar / .7z packs: unpack only the .pcm files into a temporary folder, with
# Windows' own tar (Windows 10 1803 and later; Windows 11 reads RAR and 7z) or,
# failing that, an installed 7-Zip. Returns the folder, or $null.
function Expand-Packed([string]$File, [string]$Name) {
    # PowerShell 5.1 turns a native tool's stderr into a terminating error
    # under 'Stop'; the exit code is what is checked here.
    $ErrorActionPreference = 'Continue'
    $dest = Join-Path ([IO.Path]::GetTempPath()) ('ffmq-music-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory $dest | Out-Null
    Write-Step "Unpacking $Name (this can take a minute)..."
    $tar = Join-Path $env:SystemRoot 'System32\tar.exe'
    if (Test-Path $tar) {
        & $tar -xf $File -C $dest '*.pcm' 2>$null
        if ($LASTEXITCODE -eq 0) { return $dest }
        Get-ChildItem $dest | Remove-Item -Recurse -Force
    }
    $sevenZip = $null
    foreach ($key in 'HKLM:\SOFTWARE\7-Zip', 'HKCU:\SOFTWARE\7-Zip') {
        $p = (Get-ItemProperty $key -ErrorAction SilentlyContinue).Path
        if ($p -and (Test-Path (Join-Path $p '7z.exe'))) { $sevenZip = Join-Path $p '7z.exe'; break }
    }
    if (-not $sevenZip -and (Test-Path "$env:ProgramFiles\7-Zip\7z.exe")) { $sevenZip = "$env:ProgramFiles\7-Zip\7z.exe" }
    if ($sevenZip) {
        & $sevenZip x -y -bso0 -bsp0 "-o$dest" $File '*.pcm' -r | Out-Null
        if ($LASTEXITCODE -eq 0) { return $dest }
    }
    Remove-Item -LiteralPath $dest -Recurse -Force
    Write-Step "Could not unpack $Name. Extract it yourself (for example with 7-Zip), then drop the extracted folder on Import Music Pack."
    return $null
}

$found = New-Object System.Collections.Generic.List[object]
$zips = @()
$temps = @()
$unpackFailed = $false
foreach ($p in $Paths) {
    if (-not (Test-Path -LiteralPath $p)) { Write-Step "Not found: $p"; continue }
    $item = Get-Item -LiteralPath $p
    if ($item.PSIsContainer) {
        foreach ($f in (Get-ChildItem -LiteralPath $item.FullName -Recurse -Filter *.pcm)) {
            $t = New-Track $f.Name $f.FullName $null
            if ($t) { $found.Add($t) }
        }
    } elseif ($item.Extension -eq '.zip') {
        $zip = [IO.Compression.ZipFile]::OpenRead($item.FullName); $zips += $zip
        foreach ($e in $zip.Entries) {
            $t = New-Track $e.Name $null $e
            if ($t) { $found.Add($t) }
        }
    } elseif ($item.Extension -eq '.pcm') {
        $t = New-Track $item.Name $item.FullName $null
        if ($t) { $found.Add($t) } else { Write-Step "Skipped $($item.Name): not named <name>-<number>.pcm." }
    } elseif ($item.Extension -in '.7z', '.rar') {
        $tmp = Expand-Packed $item.FullName $item.Name
        if (-not $tmp) { $unpackFailed = $true }
        if ($tmp) {
            $temps += $tmp
            foreach ($f in (Get-ChildItem -LiteralPath $tmp -Recurse -Filter *.pcm)) {
                $t = New-Track $f.Name $f.FullName $null
                if ($t) { $found.Add($t) }
            }
        }
    } else {
        Write-Step "Skipped $($item.Name): not a .zip, .rar, .7z, folder or <name>-<number>.pcm file."
    }
}

try {
    $found = @($found | Where-Object { $_.Track -ge 1 -and $_.Track -le 26 })
    if ($found.Count -eq 0) {
        Write-Step 'No MSU-1 tracks found (files named like ffmq_msu1-1.pcm). No changes made.'
        if (-not $unpackFailed) { Write-Step ('The small ffmq_msu1.zip patch kit has no music in it: the .pcm files are a separate download (see ' + (Join-Path $Music 'README.txt') + ').') }
        return
    }
    # A zip with several packs: keep the name prefix that covers the most songs.
    $prefix = ($found | Group-Object Prefix | Sort-Object Count -Descending | Select-Object -First 1).Name
    $pick = @{}
    foreach ($t in ($found | Where-Object { $_.Prefix -eq $prefix })) { $pick[$t.Track] = $t }

    # Copied and checked in a folder of their own first: the files picked can be the ones in music\ itself, and a pack
    # that cannot be read or has no music in it must leave the old tracks alone.
    $staging = Join-Path $Game ('.music-import-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
    [void][IO.Directory]::CreateDirectory($staging)
    $ok = 0; $bad = @()
    foreach ($n in ($pick.Keys | Sort-Object)) {
        $t = $pick[$n]
        $dest = Join-Path $staging ("ffmq_msu1-{0}.pcm" -f $n)
        $in = Open-Track $t
        try {
            $out = [IO.File]::Create($dest)
            try { $in.CopyTo($out) } finally { $out.Dispose() }
        } finally { $in.Dispose() }
        $head = New-Object byte[] 8
        $fs = [IO.File]::OpenRead($dest); try { [void]$fs.Read($head, 0, 8) } finally { $fs.Dispose() }
        if (Test-Pcm $head) { $ok++ } else { $bad += $t.Name; [IO.File]::Delete($dest) }
    }
    if ($ok -eq 0) { Write-Step 'None of these files is MSU-1 audio. No changes made.'; return }
    [void][IO.Directory]::CreateDirectory($Music)
    foreach ($f in [IO.Directory]::GetFiles($Music, '*.pcm')) { Remove-Item -LiteralPath $f -Force }
    foreach ($f in [IO.Directory]::GetFiles($staging)) { [IO.File]::Move($f, (Join-Path $Music (Split-Path -Leaf $f))) }

    Write-Step ''
    Write-Step ("Imported {0} of 26 songs from '{1}':" -f $ok, $prefix)
    foreach ($n in 1..26) {
        $mark = if ($pick.ContainsKey($n) -and $bad -notcontains $pick[$n].Name) { 'pack    ' } else { 'original' }
        Write-Step ("  {0,2}  {1}  {2}" -f $n, $mark, $Songs[$n])
    }
    if ($bad.Count) { Write-Step ("Not MSU-1 audio, skipped: {0}" -f ($bad -join ', ')) }
    Set-MusicFeature $true
    Write-Step ''
    Write-Step 'Replacement music is on. Start the game to hear it.'
    Write-Step 'To go back to the original music, run Import Music Pack.cmd /remove (or turn the mod off).'
} finally {
    foreach ($z in $zips) { $z.Dispose() }
    if ($staging -and [IO.Directory]::Exists($staging)) { [IO.Directory]::Delete($staging, $true) }
    foreach ($d in $temps) {
        if ((Split-Path -Leaf $d) -like 'ffmq-music-*') { Remove-Item -LiteralPath $d -Recurse -Force }
    }
}
