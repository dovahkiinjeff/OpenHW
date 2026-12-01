param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Output,
    [Parameter(Mandatory)][string]$Compiler
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/presenter_shader_source.ps1"

function Read-ShaderFile([string]$Name) {
    return [IO.File]::ReadAllText((Join-Path $Source $Name)).Replace("`r`n", "`n")
}

function Read-ShaderBlock([string]$Text, [string]$Marker) {
    $start = $Text.IndexOf($Marker, [StringComparison]::Ordinal)
    if ($start -lt 0) { throw "Missing shader marker: $Marker" }
    $start += $Marker.Length
    $end = $Text.IndexOf(')";', $start, [StringComparison]::Ordinal)
    if ($end -lt $start) { throw "Missing shader terminator: $Marker" }
    return $Text.Substring($start, $end - $start)
}

function Write-ShaderSource([string]$Name, [string]$Text) {
    $path = Join-Path $Output "$Name.hlsl"
    [IO.File]::WriteAllText($path, $Text)
    return $path
}

function Compile-Shader([string]$Name, [string]$Stage, [string]$InputFile,
                        [string]$Entry = $Name, [string[]]$Options = @()) {
    $file = Join-Path $Output 'CompiledVariant.h.tmp'
    foreach ($profile in @('6_9', '6_6')) {
        $suffix = $profile.Replace('_', '')
        $symbol = "$Name$suffix"
        $dxcArgs = @('-T', "${Stage}_$profile", '-HV', '2021', '-O3', '-Fh', $file, '-Vn', $symbol)
        if ($Stage -ne 'lib') { $dxcArgs += @('-E', $Entry) }
        # Keep the original DXR payload ABI across every library target.
        if ($Stage -eq 'lib' -and $profile -eq '6_9') { $dxcArgs += '-disable-payload-qualifiers' }
        & $Compiler @dxcArgs @Options $InputFile
        if ($LASTEXITCODE -ne 0) { throw "DXC failed for $Name, target ${Stage}_$profile" }
        $compiled = [IO.File]::ReadAllText($file)
        $start = $compiled.IndexOf('const unsigned char ', [StringComparison]::Ordinal)
        if ($start -lt 0) { throw "DXC did not emit bytecode for $symbol" }
        'inline constexpr ' + $compiled.Substring($start + 'const '.Length).TrimEnd()
    }
    Remove-Item -LiteralPath $file
    "inline constexpr ShaderVariants ${Name}{${Name}69, ${Name}66};"
}

function Write-ShaderHeader([string]$Name, [string[]]$Lines) {
    $header = @('#pragma once', '#include "D3D12ShaderVariants.h"', 'namespace hwmodern::shaders {')
    $header += $Lines
    $header += '}'
    [IO.File]::WriteAllLines((Join-Path $Output "$Name.h"), $header)
}

$legacy = Read-ShaderFile 'LegacyD3D12GL.cpp'
$legacyBody = Read-ShaderBlock $legacy 'const char *legacyShader = R"('
$legacyIncludes = ')"' + "`n" + '#include "ShipReflectionShader.inc"' + "`n" +
    '#include "RasterMissionLightingShader.inc"' + "`n" + 'R"('
if (!$legacyBody.Contains($legacyIncludes)) { throw 'Missing legacy shader include boundary' }
$missionLighting = Read-ShaderBlock ((Read-ShaderFile 'RasterMissionLightingShader.inc').TrimEnd() + ';') 'R"('
$legacyBody = $legacyBody.Replace($legacyIncludes, (Read-ShaderFile 'ShipReflection.hlsli') + $missionLighting)
$legacySource = Write-ShaderSource 'LegacyRasterVariants' $legacyBody
$skySource = Write-ShaderSource 'MissionSkyVariants' (Read-ShaderBlock $legacy 'const char *missionSkyShader = R"(')
$backgroundSource = Write-ShaderSource 'BackgroundVariants' (Read-ShaderBlock `
    (Read-ShaderFile 'RemasteredSceneD3D12.inc') 'static const char *backgroundVertexShader = R"(')
$raster = @()
$raster += Compile-Shader LegacyVS vs $legacySource
$raster += Compile-Shader LegacyShipInstanceVS vs $legacySource
$raster += Compile-Shader LegacyShipIndirectVS vs $legacySource
$raster += Compile-Shader BuildShipDrawsCS cs (Join-Path $Source 'ShipIndirect.hlsl')
$raster += Compile-Shader LegacyPS ps $legacySource
$raster += Compile-Shader LegacyEffectPS ps $legacySource
$raster += Compile-Shader LegacyGlowMotionPS ps $legacySource
$raster += Compile-Shader LitOpaquePS ps $legacySource LegacyPS @('-D', 'HW_MISSION_LIGHTING=1', '-D', 'HW_MISSION_ALPHA_TEST=0')
$raster += Compile-Shader LitCutoutPS ps $legacySource LegacyPS @('-D', 'HW_MISSION_LIGHTING=1', '-D', 'HW_MISSION_ALPHA_TEST=1')
$raster += Compile-Shader MissionShadowVS vs $legacySource
$raster += Compile-Shader MissionShadowPS ps $legacySource
$raster += Compile-Shader MissionSkyVS vs $skySource
$raster += Compile-Shader MissionSkyPS ps $skySource
$raster += Compile-Shader BackgroundVS vs $backgroundSource
Write-ShaderHeader 'RasterShaderVariants' $raster

$presenterFile = Join-Path $Source 'ModernGraphics.cpp'
$presenterBody = Get-PresenterShaderSource -Source $presenterFile
$presenterSource = Write-ShaderSource 'PresenterVariants' $presenterBody
$presenter = Read-ShaderFile 'ModernGraphics.cpp'
$editBlock = [regex]::Match($presenter, '(?s)const CloudGuideShaderEdit cloudGuideShaderEdits\[\] = \{(.*?)\n\};')
$edits = [regex]::Matches($editBlock.Groups[1].Value, '(?s)R"\((.*?)\)"')
if ($edits.Count -lt 2 -or $edits.Count % 2 -ne 0) { throw 'Invalid cloud guide edits' }
for ($i = 0; $i -lt $edits.Count; $i += 2) {
    $before = $edits[$i].Groups[1].Value
    if ($presenterBody.IndexOf($before) -lt 0 -or $presenterBody.IndexOf($before) -ne $presenterBody.LastIndexOf($before)) {
        throw "Cloud guide edit $i must match exactly once"
    }
    $presenterBody = $presenterBody.Replace($before, $edits[$i + 1].Groups[1].Value)
}
$guidedSource = Write-ShaderSource 'CloudGuideVariants' ($presenterBody + `
    (Read-ShaderBlock $presenter 'const char cloudGuideShaderEntry[] = R"('))
$compositeSource = Write-ShaderSource 'FrameCompositeVariants' (Read-ShaderBlock `
    (Read-ShaderFile 'FrameGenerationCompositeShader.h') 'inline constexpr char frameGenerationCompositeShader[] = R"(')
$effectsSource = Write-ShaderSource 'EffectGuideVariants' (Read-ShaderBlock `
    (Read-ShaderFile 'FGEffectGuides.cpp') 'const char effectGuideShader[] = R"(')
$present = @()
$present += Compile-Shader PresentVS vs $presenterSource
$present += Compile-Shader PresentPS ps $presenterSource
$present += Compile-Shader DustScreenPS ps $presenterSource DustScreenPS @('-Gfp')
$present += Compile-Shader GoodGodRaysPS ps $presenterSource
$present += Compile-Shader DustScreenGuidedPS ps $guidedSource DustScreenGuidedPS @('-Gfp')
$present += Compile-Shader BuildDustFroxelCS cs $presenterSource BuildDustFroxelCS @('-D', 'DUST_FROXEL_COMPUTE=1')
$present += Compile-Shader BuildDustSunColumnsCS cs $presenterSource BuildDustSunColumnsCS @('-D', 'DUST_FROXEL_COMPUTE=1', '-D', 'DUST_RAY_QUERY=1')
$present += Compile-Shader CompositeVS vs $compositeSource
$present += Compile-Shader CompositePS ps $compositeSource
Write-ShaderHeader 'PresenterShaderVariants' $present
Write-ShaderHeader 'EffectGuideShaderVariants' (Compile-Shader MergeEffectGuides cs $effectsSource)

$raySource = Join-Path $Source 'ModernRaytracing.hlsl'
$ray = @()
$ray += Compile-Shader Raytracing lib $raySource
$ray += Compile-Shader RaytracingFeedback lib $raySource RaytracingFeedback @('-D', 'HW_MATERIAL_SAMPLER_FEEDBACK=1')
$ray += Compile-Shader MaterialMipFeedback cs (Join-Path $Source 'MaterialMipFeedback.hlsl') MaterialMipFeedbackCS
Write-ShaderHeader 'RaytracingShaderVariants' $ray
