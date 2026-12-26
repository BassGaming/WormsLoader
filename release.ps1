# Builds the files of a GitHub release into build\release: the full zip for new players, plus every file on its
# own, update.txt and mods.txt, which the in-game updater reads. Publishes nothing; prints the command that does.
$ErrorActionPreference = 'Stop'
$mods = Get-Content "$PSScriptRoot\mods.txt" | ForEach-Object { $_.Split('|')[0] } # what players get

& "$PSScriptRoot\build.bat"
if ($LASTEXITCODE) { throw 'build failed' }
$out = "$PSScriptRoot\build\out"
$rel = "$PSScriptRoot\build\release"
if (Test-Path $rel) { Remove-Item $rel -Recurse -Force }
New-Item -ItemType Directory "$rel\zip\Mods" | Out-Null
$lines = @()

function Get-Version($file, $pattern) {
    $m = [regex]::Match((Get-Content $file -Raw), $pattern)
    if (-not $m.Success) { throw "no version found in $file" }
    $m.Groups[1].Value
}
function Add-Component($name, $version, $files) {
    foreach ($f in $files) {
        $path = $f.FullName.Substring($out.Length + 1)
        $asset = ($path -replace '^Mods\\[^\\]+\\', '') -replace '[^A-Za-z0-9._-]', '_'
        if ($asset -ne "$name.dll" -and $name -ne 'WormsLoader') { $asset = "${name}_$asset" }
        Copy-Item $f.FullName "$rel\$asset"
        $script:lines += "$name|$version|$path|$asset|$((Get-FileHash $f.FullName -Algorithm SHA256).Hash.ToLower())"
    }
}

$loader = Get-Version "$PSScriptRoot\WormsLoader\src\loader.h" 'kLoaderVersion = "([\d.]+)"'
Add-Component 'WormsLoader' $loader (Get-Item "$out\dinput8.dll")
Copy-Item "$out\dinput8.dll", "$PSScriptRoot\README.md" "$rel\zip"
foreach ($m in $mods) {
    $v = Get-Version "$PSScriptRoot\$m\$($m.ToLower()).cpp" "kInfo = \{\s*`"$m`",\s*`"([\d.]+)`""
    Add-Component $m $v (Get-ChildItem "$out\Mods\$m" -Recurse -File)
    Copy-Item "$out\Mods\$m" "$rel\zip\Mods" -Recurse
}
[IO.File]::WriteAllLines("$rel\update.txt", [string[]]$lines) # UTF-8 without BOM
Copy-Item "$PSScriptRoot\mods.txt" $rel # descriptions for the in-game download page
Compress-Archive "$rel\zip\*" "$rel\WormsLoader-$loader.zip"
Remove-Item "$rel\zip" -Recurse -Force
$lines
"`nTo publish (every release must contain all of these files, also the unchanged ones):"
"gh release create v$loader (Get-ChildItem build\release).FullName --title `"WormsLoader $loader`" --generate-notes"
