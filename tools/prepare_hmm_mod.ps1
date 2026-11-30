# Prepare a loose port mod using Heavy Mod Manager's own archive merger.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ModFolder,
    [Parameter(Mandatory)][string]$GameFiles,
    [Parameter(Mandatory)][string]$Destination,
    [Parameter(Mandatory)][string]$ManagerFolder,
    [string]$DotNet = 'dotnet'
)
$ErrorActionPreference = 'Stop'
$mod = (Resolve-Path -LiteralPath $ModFolder).Path
$disc = (Resolve-Path -LiteralPath $GameFiles).Path
$manager = (Resolve-Path -LiteralPath $ManagerFolder).Path
$dest = [IO.Path]::GetFullPath($Destination)
$parent = Split-Path -Parent $dest
if (!(Test-Path -LiteralPath $parent -PathType Container)) { throw 'Choose an existing parent folder.' }
if (Test-Path -LiteralPath $dest) { throw 'Choose a new output folder.' }
foreach ($inputDir in $mod,$disc,$manager) {
    if ($dest.StartsWith($inputDir.TrimEnd('\')+'\',[StringComparison]::OrdinalIgnoreCase)) {
        throw 'Choose an output folder outside the source folders.'
    }
}
$manifest = Get-Content -Encoding UTF8 -Raw -LiteralPath (Join-Path $mod 'mod.json') | ConvertFrom-Json
foreach ($patch in 'DOLPatches','ArCodes','GeckoCodes','IpsPatchBase64') {
    if ($manifest.$patch) { throw "The mod requires $patch, which the native port cannot apply." }
}
$source = (Resolve-Path -LiteralPath (Join-Path $mod 'files')).Path
$merge = @{}
foreach ($line in ($manifest.MergeFiles -split '\r?\n')) {
    $rel = $line.Trim().Replace('/','\')
    if (!$rel) { continue }
    if ([IO.Path]::IsPathRooted($rel) -or $rel -match '(^|\\)\.\.?(\\|$)|:') { throw "Invalid merge path: $rel" }
    $merge[$rel] = $true
}
$work = Join-Path $parent ('.prepare-'+[Guid]::NewGuid())
[void][IO.Directory]::CreateDirectory($work)
try {
    $result = Join-Path $work 'result'
    $outFiles = Join-Path $result 'files'
    [void][IO.Directory]::CreateDirectory($outFiles)
    $dll = (Resolve-Path -LiteralPath (Join-Path $manager 'HeavyModManager.dll')).Path
    $bridge = Join-Path $work 'Merge.exe'
    $code = @'
using System;
using System.IO;
using System.Reflection;
class Merge {
    public static void Main(string[] args) {
        string dir = Path.GetDirectoryName(args[0]);
        AppDomain.CurrentDomain.AssemblyResolve += delegate(object sender, ResolveEventArgs e) {
            string path = Path.Combine(dir, new AssemblyName(e.Name).Name + ".dll");
            return File.Exists(path) ? Assembly.LoadFrom(path) : null;
        };
        Assembly.LoadFrom(args[0]).GetType("HeavyModManager.Functions.HipManager", true)
            .GetMethod("MergeInto", new Type[] { typeof(string), typeof(string) })
            .Invoke(null, new object[] { args[1], args[2] });
    }
}
'@
    $cs = Join-Path $work 'Merge.cs'
    [IO.File]::WriteAllText($cs,$code)
    & "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo "/out:$bridge" $cs
    if ($LASTEXITCODE) { throw 'Cannot build the local helper for Heavy Mod Manager.' }
    foreach ($file in Get-ChildItem -LiteralPath $source -Recurse -File) {
        $rel = $file.FullName.Substring($source.TrimEnd('\').Length+1)
        $target = Join-Path $outFiles $rel
        [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target))
        if ($merge.ContainsKey($rel)) {
            $base = Join-Path $disc $rel
            if (!(Test-Path -LiteralPath $base -PathType Leaf)) { throw "Missing disc package: $rel" }
            # The merger interprets both inputs in the disc package's byte order.
            foreach ($package in $base,$file.FullName) {
                $stream = [IO.File]::OpenRead($package)
                try {
                    $header = New-Object byte[] 512
                    $n = $stream.Read($header,0,$header.Length)
                    $p = [Text.Encoding]::ASCII.GetString($header,0,$n)
                    if ($p -cnotmatch '(?s)PLAT.{4}GC\x00') { throw "Expected a GameCube package: $package" }
                } finally { $stream.Dispose() }
            }
            [IO.File]::Copy($base,$target)
            & $DotNet exec --runtimeconfig (Join-Path $manager 'HeavyModManager.runtimeconfig.json') $bridge $dll $file.FullName $target
            if ($LASTEXITCODE) { throw "Heavy Mod Manager could not merge $rel." }
            $merge.Remove($rel)
        } else {
            [IO.File]::Copy($file.FullName,$target)
        }
    }
    if ($merge.Count) { throw "Missing mod package: $($merge.Keys -join ', ')" }
    if ($manifest.INIReplacements) {
        $ini = [IO.Directory]::CreateDirectory((Join-Path $result 'ini'))
        [IO.File]::WriteAllText((Join-Path $ini.FullName 'sb04.ini'),$manifest.INIReplacements)
    }
    [IO.Directory]::Move($result,$dest)
    Write-Output "Prepared mod at $dest"
} finally {
    # Only clean the private staging folder created in this invocation.
    if ([IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($work)) -eq $parent -and
        [IO.Path]::GetFileName($work) -match '^\.prepare-[0-9a-f-]{36}$') {
        Remove-Item -LiteralPath $work -Force -Recurse
    }
}
