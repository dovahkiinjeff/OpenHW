param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Output,
    [Parameter(Mandatory)][string]$Compiler
)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $Output | Out-Null
function Block([string]$Text,[string]$Marker) {
    $start=$Text.IndexOf($Marker,[StringComparison]::Ordinal)
    if($start -lt 0){throw "Missing shader marker $Marker"}
    $start+=$Marker.Length
    $end=$Text.IndexOf(')";',$start,[StringComparison]::Ordinal)
    if($end -lt $start){throw "Missing shader terminator $Marker"}
    $Text.Substring($start,$end-$start)
}
$raster=[IO.File]::ReadAllText((Join-Path $Source 'LegacyD3D11Renderer.inc')).Replace("`r`n","`n")
$body=Block $raster 'const char *shader='
$body=$body.Substring($body.IndexOf('R"(')+3)
$reflection=[IO.File]::ReadAllText((Join-Path $Source 'ShipReflection.hlsli'))
$body=$reflection+$body
$body=$body.Replace('o.p=float4(p.x,p.y,(p.z+p.w)*0.5,p.w)','o.p=float4(p.x,-p.y,(p.z+p.w)*0.5,p.w)')
$body=$body.Replace('else o.p=float4(i.p.x,-i.p.y,i.p.z,i.p.w)','else o.p=float4(i.p.x,i.p.y,i.p.z,i.p.w)')
$legacy=[IO.File]::ReadAllText((Join-Path $Source 'LegacyD3D12GL.cpp'))
$sky=Block $legacy 'const char *missionSkyShader = R"('
# Direct presentation uses the upright scene convention. The compatibility
# sky shader ordinarily renders into a bottom-up intermediate for DX12.

$header=[Collections.Generic.List[string]]::new()
$header.Add('#pragma once')
$header.Add('namespace hwvulkan::shaders {')
foreach($job in @(@('RasterVS','VS','vs',$body),@('RasterPS','PS','ps',$body),
    @('ShadowVS','ShadowVS','vs',$body),@('ShadowPS','ShadowPS','ps',$body),
    @('SkyVS','MissionSkyVS','vs',$sky),@('SkyPS','MissionSkyPS','ps',$sky))) {
    $inputPath=Join-Path $Output ($job[0]+'.hlsl')
    $compiled=Join-Path $Output ($job[0]+'.tmp.h')
    [IO.File]::WriteAllText($inputPath,$job[3])
    $options=@('-spirv','-fspv-target-env=vulkan1.1','-fvk-use-dx-layout','-fvk-use-dx-position-w','-fvk-b-shift','0','0','-fvk-t-shift','16','0','-fvk-s-shift','32','0','-T',($job[2]+'_6_0'),'-E',$job[1],'-O3','-Fh',$compiled,'-Vn',$job[0],$inputPath)
    if($job[2] -eq 'vs'){$options+='-fvk-invert-y'}
    & $Compiler @options
    if($LASTEXITCODE -ne 0){throw "Vulkan SPIR-V compilation failed: $($job[0])"}
    $text=[IO.File]::ReadAllText($compiled)
    $offset=$text.IndexOf('const unsigned char ')
    if($offset -lt 0){throw 'DXC did not emit SPIR-V'}
    $header.Add('alignas(4) inline constexpr '+$text.Substring($offset+'const '.Length))
    Remove-Item -LiteralPath $compiled
}
$header.Add('}')
[IO.File]::WriteAllLines((Join-Path $Output 'VulkanShaders.h'),$header)

# Native ray shaders retain the production lighting/material algorithms. Vulkan
# addresses geometry through a shared global table instead of DXR local roots.
$ray=[IO.File]::ReadAllText((Join-Path $Source 'ModernRaytracing.hlsl'))
$ray=$ray.Replace('#include "ShipReflection.hlsli"',$reflection)
$ray=$ray.Replace('StructuredBuffer<float3> Vertices : register(t0, space1);','StructuredBuffer<float3> Vertices : register(t21);' + "`n" + 'StructuredBuffer<uint4> GeometryOffsets : register(t24);')
$ray=$ray.Replace('StructuredBuffer<uint3> Triangles : register(t1, space1);','StructuredBuffer<uint3> Triangles : register(t22);')
$ray=$ray.Replace('StructuredBuffer<TriangleSurface> Surfaces : register(t2, space1);','StructuredBuffer<TriangleSurface> Surfaces : register(t23);')
$ray=$ray.Replace('Triangles[PrimitiveIndex()]','(Triangles[GeometryOffsets[InstanceID()].y + PrimitiveIndex()] + GeometryOffsets[InstanceID()].xxx)')
$ray=$ray.Replace('Surfaces[PrimitiveIndex()]','Surfaces[GeometryOffsets[InstanceID()].z + PrimitiveIndex()]')
$rayPath=Join-Path $Output 'NativeRaytracing.hlsl';[IO.File]::WriteAllText($rayPath,$ray)
$rayHeader=[Collections.Generic.List[string]]::new();$rayHeader.Add('#pragma once');$rayHeader.Add('namespace hwvulkan::shaders {')
foreach($entry in @('RayGeneration','PrimaryMiss','ShadowMiss','ShadowClosestHit','SurfaceAnyHit','PrimaryClosestHit')){
    $compiled=Join-Path $Output ($entry+'.tmp.h')
    $options=@('-spirv','-fspv-target-env=vulkan1.2','-fspv-use-unknown-image-format','-fvk-use-dx-layout','-fvk-use-dx-position-w','-fvk-b-shift','0','0','-fvk-t-shift','16','0','-fvk-u-shift','64','0','-fvk-s-shift','96','0','-T','lib_6_3','-E',$entry,'-O3','-Fh',$compiled,'-Vn',$entry,$rayPath)
    & $Compiler @options
    if($LASTEXITCODE -ne 0){throw "Vulkan ray shader failed: $entry"}
    $text=[IO.File]::ReadAllText($compiled);$offset=$text.IndexOf('const unsigned char ')
    if($offset -lt 0){throw 'DXC did not emit ray SPIR-V'}
    $rayHeader.Add('alignas(4) inline constexpr '+$text.Substring($offset+'const '.Length));Remove-Item -LiteralPath $compiled
}
$rayHeader.Add('}');[IO.File]::WriteAllLines((Join-Path $Output 'VulkanRayShaders.h'),$rayHeader)

. "$PSScriptRoot/presenter_shader_source.ps1"
$presenter=Get-PresenterShaderSource -Source (Join-Path $Source 'ModernGraphics.cpp')
$presenterPath=Join-Path $Output 'NativePresenter.hlsl';[IO.File]::WriteAllText($presenterPath,$presenter)
$header=[Collections.Generic.List[string]]::new();$header.Add('#pragma once');$header.Add('namespace hwvulkan::shaders {')
foreach($job in @(@('PresentVS','vs',@()),@('PresentPS','ps',@()),@('DustScreenPS','ps',@('-Gfp')),@('GoodGodRaysPS','ps',@()),
    @('BuildDustFroxelCS','cs',@('-D','DUST_FROXEL_COMPUTE=1')),@('BuildDustFroxelRayCS','cs',@('-D','DUST_FROXEL_COMPUTE=1','-D','DUST_RAY_QUERY=1'),'BuildDustFroxelCS'),@('BuildDustSunColumnsCS','cs',@('-D','DUST_FROXEL_COMPUTE=1','-D','DUST_RAY_QUERY=1')))){
    $entry=$job[0];$function=if($job.Length -gt 3){$job[3]}else{$entry};$compiled=Join-Path $Output ($entry+'.tmp.h')
    $options=@('-spirv','-fspv-target-env=vulkan1.2','-fspv-use-unknown-image-format','-fvk-use-dx-layout','-fvk-use-dx-position-w','-fvk-b-shift','0','0','-fvk-t-shift','16','0','-fvk-u-shift','64','0','-fvk-s-shift','96','0','-T',($job[1]+'_6_5'),'-E',$function,'-O3','-Fh',$compiled,'-Vn',$entry,$presenterPath)
    if($job[1] -eq 'vs'){$options+='-fvk-invert-y'}
    $options+=$job[2];& $Compiler @options
    if($LASTEXITCODE -ne 0){throw "Vulkan compositor shader failed: $entry"}
    $text=[IO.File]::ReadAllText($compiled);$offset=$text.IndexOf('const unsigned char ')
    if($offset -lt 0){throw 'DXC did not emit compositor SPIR-V'}
    $header.Add('alignas(4) inline constexpr '+$text.Substring($offset+'const '.Length));Remove-Item -LiteralPath $compiled
}
$modern=[IO.File]::ReadAllText((Join-Path $Source 'ModernGraphics.cpp')).Replace("`r`n","`n")
$editStart=$modern.IndexOf('const CloudGuideShaderEdit cloudGuideShaderEdits[]')
$editEnd=$modern.IndexOf('const char cloudGuideShaderEntry[]',$editStart)
$pieces=[regex]::Matches($modern.Substring($editStart,$editEnd-$editStart),'R"\((.*?)\)"',[Text.RegularExpressions.RegexOptions]::Singleline)
if($pieces.Count -ne 8){throw 'Cloud guidance edit table changed'}
$guided=$presenter
for($i=0;$i -lt $pieces.Count;$i+=2){$before=$pieces[$i].Groups[1].Value;$after=$pieces[$i+1].Groups[1].Value
    if($guided.IndexOf($before) -lt 0 -or $guided.IndexOf($before) -ne $guided.LastIndexOf($before)){throw 'Cloud guidance edit is not unique'}
    $guided=$guided.Replace($before,$after)
}
$guided+=Block $modern 'const char cloudGuideShaderEntry[] = R"('
$guidedPath=Join-Path $Output 'NativePresenterGuided.hlsl';[IO.File]::WriteAllText($guidedPath,$guided)
$compiled=Join-Path $Output 'DustScreenGuidedPS.tmp.h'
& $Compiler '-spirv' '-fspv-target-env=vulkan1.2' '-fspv-use-unknown-image-format' '-fvk-use-dx-layout' '-fvk-use-dx-position-w' '-fvk-b-shift' '0' '0' '-fvk-t-shift' '16' '0' '-fvk-u-shift' '64' '0' '-fvk-s-shift' '96' '0' '-T' 'ps_6_5' '-E' 'DustScreenGuidedPS' '-O3' '-Gfp' '-Fh' $compiled '-Vn' 'DustScreenGuidedPS' $guidedPath
if($LASTEXITCODE -ne 0){throw 'Native guided cloud shader failed'}
$text=[IO.File]::ReadAllText($compiled);$offset=$text.IndexOf('const unsigned char ');$header.Add('alignas(4) inline constexpr '+$text.Substring($offset+'const '.Length));Remove-Item -LiteralPath $compiled
$guide=Block ([IO.File]::ReadAllText((Join-Path $Source 'FGEffectGuides.cpp'))) 'const char effectGuideShader[] = R"('
$guidePath=Join-Path $Output 'NativeEffectGuideMerge.hlsl';[IO.File]::WriteAllText($guidePath,$guide)
$compiled=Join-Path $Output 'MergeEffectGuides.tmp.h'
& $Compiler '-spirv' '-fspv-target-env=vulkan1.2' '-fspv-use-unknown-image-format' '-fvk-use-dx-layout' '-fvk-b-shift' '0' '0' '-fvk-t-shift' '16' '0' '-fvk-u-shift' '64' '0' '-T' 'cs_6_0' '-E' 'MergeEffectGuides' '-O3' '-Fh' $compiled '-Vn' 'MergeEffectGuides' $guidePath
if($LASTEXITCODE -ne 0){throw 'Native effect guide merge shader failed'}
$text=[IO.File]::ReadAllText($compiled);$offset=$text.IndexOf('const unsigned char ');$header.Add('alignas(4) inline constexpr '+$text.Substring($offset+'const '.Length));Remove-Item -LiteralPath $compiled
$header.Add('}');[IO.File]::WriteAllLines((Join-Path $Output 'VulkanCompositeShaders.h'),$header)

$full=Block $legacy 'const char *legacyShader = R"('
$mission=Block (([IO.File]::ReadAllText((Join-Path $Source 'RasterMissionLightingShader.inc'))).TrimEnd()+';') 'R"('
$boundary='\)"\s*#include "ShipReflectionShader.inc"\s*#include "RasterMissionLightingShader.inc"\s*R"\('
$full=[regex]::Replace($full,$boundary,[Text.RegularExpressions.MatchEvaluator]{param($match) $reflection+$mission})
$pointOutput=@'
struct PSInput
{
#if defined(HW_NATIVE_VERTEX)
    [[vk::builtin("PointSize")]] float pointSize : PSIZE;
#endif
'@
$full=[regex]::Replace($full,'struct PSInput\s*\{',$pointOutput)
$full=$full.Replace('PSInput output;',"PSInput output;`n#if defined(HW_NATIVE_VERTEX)`n    output.pointSize=1.0;`n#endif")
$fullPath=Join-Path $Output 'NativeFullRaster.hlsl';[IO.File]::WriteAllText($fullPath,$full)
$header=[Collections.Generic.List[string]]::new();$header.Add('#pragma once');$header.Add('namespace hwvulkan::shaders {')
foreach($job in @(@('FullVS','LegacyVS','vs',@()),@('FullPS','LegacyPS','ps',@()),@('LitPS','LegacyPS','ps',@('-D','HW_MISSION_LIGHTING=1','-D','HW_MISSION_ALPHA_TEST=1')),
    @('FullShadowVS','MissionShadowVS','vs',@()),@('FullShadowPS','MissionShadowPS','ps',@()),@('EffectPS','LegacyEffectPS','ps',@()),@('LitEffectPS','LegacyEffectPS','ps',@('-D','HW_MISSION_LIGHTING=1','-D','HW_MISSION_ALPHA_TEST=1')),@('GlowPS','LegacyGlowMotionPS','ps',@()))){
    $compiled=Join-Path $Output ($job[0]+'.tmp.h');$options=@('-spirv','-fspv-target-env=vulkan1.2','-fspv-use-unknown-image-format','-fvk-use-dx-layout','-fvk-use-dx-position-w','-fvk-b-shift','0','0','-fvk-t-shift','16','0','-fvk-s-shift','32','0','-T',($job[2]+'_6_0'),'-E',$job[1],'-O3','-Fh',$compiled,'-Vn',$job[0],$fullPath)
    if($job[2] -eq 'vs'){$options+=@('-fvk-invert-y','-D','HW_NATIVE_VERTEX=1')}
    $options+=$job[3];& $Compiler @options;if($LASTEXITCODE -ne 0){throw "Vulkan full raster shader failed: $($job[0])"}
    $text=[IO.File]::ReadAllText($compiled);$offset=$text.IndexOf('const unsigned char ');if($offset -lt 0){throw 'No full raster SPIR-V'}
    $header.Add('alignas(4) inline constexpr '+$text.Substring($offset+'const '.Length));Remove-Item -LiteralPath $compiled
}
$header.Add('}');[IO.File]::WriteAllLines((Join-Path $Output 'VulkanFullRasterShaders.h'),$header)

$background=Block ([IO.File]::ReadAllText((Join-Path $Source 'RemasteredSceneD3D12.inc'))) 'static const char *backgroundVertexShader = R"('
$backgroundPath=Join-Path $Output 'NativeBackground.hlsl';[IO.File]::WriteAllText($backgroundPath,$background)
$header=[Collections.Generic.List[string]]::new();$header.Add('#pragma once');$header.Add('namespace hwvulkan::shaders {')
foreach($job in @(@('BackgroundVS','vs',$background),@('BackgroundTestPS','ps',($background+"`nfloat4 BackgroundPS(BackgroundOutput input):SV_Target{return float4(.25,.75,.125,1);}")))){
    [IO.File]::WriteAllText($backgroundPath,$job[2]);$compiled=Join-Path $Output ($job[0]+'.tmp.h')
    $entry=if($job[1] -eq 'vs'){'BackgroundVS'}else{'BackgroundPS'}
    $options=@('-spirv','-fspv-target-env=vulkan1.2','-fvk-use-dx-layout','-fvk-use-dx-position-w','-fvk-b-shift','0','0','-fvk-t-shift','16','0','-fvk-s-shift','32','0','-T',($job[1]+'_6_0'),'-E',$entry,'-O3','-Fh',$compiled,'-Vn',$job[0],$backgroundPath)
    if($job[1] -eq 'vs'){$options+='-fvk-invert-y'}
    & $Compiler @options;if($LASTEXITCODE -ne 0){throw 'Vulkan background shader failed'}
    $text=[IO.File]::ReadAllText($compiled);$offset=$text.IndexOf('const unsigned char ')
    $header.Add('alignas(4) inline constexpr '+$text.Substring($offset+'const '.Length));Remove-Item -LiteralPath $compiled
}
$header.Add('}');[IO.File]::WriteAllLines((Join-Path $Output 'VulkanBackgroundShaders.h'),$header)
