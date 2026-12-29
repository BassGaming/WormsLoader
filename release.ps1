# Builds the files of a GitHub release into build\release: the full zip for new players, plus every file on its
# own, update.txt and mods.txt, which the in-game updater reads. Publishes nothing; prints the command that does.
# The zip for Nexus Mods (loader without auto-updater) goes to build\nexus: it must not land in the GitHub release.
$ErrorActionPreference = 'Stop'
$mods = Get-Content "$PSScriptRoot\mods.txt" | ForEach-Object { $_.Split('|')[0] } # what players get

& "$PSScriptRoot\build.bat"
if ($LASTEXITCODE) { throw 'build failed' }
$out = "$PSScriptRoot\build\out"
$rel = "$PSScriptRoot\build\release"
if (Test-Path $rel) { Remove-Item $rel -Recurse -Force }
New-Item -ItemType Directory "$rel\zip\Mods" | Out-Null
$lines = @()
# Rebuilding changes a DLL's bytes, and the lobby mod check compares file hashes. So a component whose version is
# already published is shipped exactly as published, in the GitHub release and in the Nexus zip.
$web = 'https://github.com/BassGaming/WormsLoader/releases/latest/download'
$published = (Invoke-RestMethod "$web/update.txt") -split '\r?\n' | Where-Object { $_ }

function Get-Version($file, $pattern) {
    $m = [regex]::Match((Get-Content $file -Raw), $pattern)
    if (-not $m.Success) { throw "no version found in $file" }
    $m.Groups[1].Value
}
function Add-Component($name, $version, $files) {
    $old = @($published | Where-Object { $_.StartsWith("$name|$version|") })
    if ($old) { "$name $version is already published: reusing those files (bump its version if you changed it)" }
    foreach ($line in $old) {
        $f = $line.Split('|')
        Invoke-WebRequest "$web/$($f[3])" -OutFile "$rel\$($f[3])" -UseBasicParsing
        if ((Get-FileHash "$rel\$($f[3])").Hash -ne $f[4]) { throw "$($f[3]): checksum mismatch" }
        New-Item -ItemType Directory -Force (Split-Path "$rel\zip\$($f[2])") | Out-Null
        Copy-Item "$rel\$($f[3])" "$rel\zip\$($f[2])"
        $script:lines += $line
    }
    if ($old) { return }
    foreach ($f in $files) {
        $path = $f.FullName.Substring($out.Length + 1)
        $asset = ($path -replace '^Mods\\[^\\]+\\', '') -replace '[^A-Za-z0-9._-]', '_'
        if ($asset -ne "$name.dll" -and $name -ne 'WormsLoader') { $asset = "${name}_$asset" }
        Copy-Item $f.FullName "$rel\$asset"
        New-Item -ItemType Directory -Force (Split-Path "$rel\zip\$path") | Out-Null
        Copy-Item $f.FullName "$rel\zip\$path"
        $script:lines += "$name|$version|$path|$asset|$((Get-FileHash $f.FullName -Algorithm SHA256).Hash.ToLower())"
    }
}

$loader = Get-Version "$PSScriptRoot\WormsLoader\src\loader.h" 'kLoaderVersion = "([\d.]+)"'
Add-Component 'WormsLoader' $loader (Get-Item "$out\dinput8.dll")
Copy-Item "$PSScriptRoot\README.md" "$rel\zip"
foreach ($m in $mods) {
    $v = Get-Version "$PSScriptRoot\$m\$($m.ToLower()).cpp" "kInfo = \{\s*`"$m`",\s*`"([\d.]+)`""
    Add-Component $m $v (Get-ChildItem "$out\Mods\$m" -Recurse -File)
}
[IO.File]::WriteAllLines("$rel\update.txt", [string[]]$lines) # UTF-8 without BOM
Copy-Item "$PSScriptRoot\mods.txt" $rel # descriptions for the in-game download page
# "-Install": GitHub names its automatic source zip of tag v1.2.3 "WormsLoader-1.2.3.zip", players mixed them up.
Compress-Archive "$rel\zip\*" "$rel\WormsLoader-$loader-Install.zip"
Copy-Item "$PSScriptRoot\build\nexus\dinput8.dll" "$rel\zip" -Force
$nexus = "$PSScriptRoot\build\nexus\WormsLoader-$loader-Nexus.zip"
Compress-Archive "$rel\zip\*" $nexus -Force
Remove-Item "$rel\zip" -Recurse -Force
$lines
"`nTo publish (every release must contain all of these files, also the unchanged ones):"
"gh release create v$loader (Get-ChildItem build\release).FullName --title `"WormsLoader $loader`" --generate-notes"
"`nThen upload to Nexus Mods by hand: $nexus"
