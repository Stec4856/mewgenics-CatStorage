param([string]$Zig='zig',[string]$Header="$PSScriptRoot/vendor/mewjector.h",[string]$SQLite)
$ErrorActionPreference='Stop'
$out="$PSScriptRoot/build"
$stage="$out/CatStorage"
New-Item -ItemType Directory -Force -Path "$out/include/vendor",$stage | Out-Null
if ((Get-FileHash -LiteralPath $Header).Hash -ne '2181E1D7A3AF82C4369D77A9FCED63304D421D422D5FBCF807AF167CA3B668E4') { throw 'Unexpected Mewjector header; verify API v3 compatibility first.' }
Copy-Item -LiteralPath $Header -Destination "$out/include/vendor/mewjector.h" -Force
& $Zig cc -O2 -Wall -Werror -std=c11 -shared -I "$out/include" "$PSScriptRoot/src/CatStorage.c" -o "$stage/CatStorage.dll" -luser32 -lgdi32 -lmsimg32 -lgdiplus -lole32 -lopengl32 -s
if ($LASTEXITCODE) { throw 'Compile failed' }
if (!$SQLite) { Write-Output "$stage/CatStorage.dll"; return }
Copy-Item -LiteralPath $SQLite -Destination "$stage/CatStorage_sqlite.dll" -Force
$files=@('description.json','preview.png','modinfo.gon')
foreach($name in $files){ Copy-Item "$PSScriptRoot/mod/$name" $stage -Force }
Copy-Item "$PSScriptRoot/LICENSE" $stage -Force
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip="$out/CatStorage-0.5.1.zip"
$stream=[IO.File]::Open($zip,[IO.FileMode]::Create)
try {
 $archive=New-Object IO.Compression.ZipArchive($stream,[IO.Compression.ZipArchiveMode]::Create)
 try { foreach($name in ($files+@('LICENSE','CatStorage.dll','CatStorage_sqlite.dll'))){ [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive,"$stage/$name","CatStorage/$name") } } finally { $archive.Dispose() }
} finally { $stream.Dispose() }
Write-Output $zip
