# Mutacni kontrola testu: jsou testy PRUKAZNE?
#
# Kazda polozka seznamu nize je jedna umyslna chyba v kodu enginu. Skript ji
# docasne zanese do zdrojaku, postavi testy a overi, ze aspon jedna kontrola
# SELZE. Mutace, kterou testy neodhali, znamena diru v testech - ne v kodu.
# Puvodni soubor se vzdy vrati zpet (i pri chybe nebo preruseni skriptu).
#
# Pouziti (z korene repa):
#   powershell -NoProfile -ExecutionPolicy Bypass -File GLibppTests\mutace.ps1
#   ... -Filter "registr"      jen mutace, jejichz nazev obsahuje text
#   ... -Filter "a:|b: x"      vic textu oddelenych "|" = mutace, ktere obsahuji
#                              kterykoli z nich (nazvy mutaci "|" neobsahuji)
#   ... -List                  jen vypise seznam
#   ... -Part 2/4              jen druha ctvrtina vybranych mutaci (kazda ctvrta);
#                              casti smi bezet soubezne, ale kazda ve SVEM git
#                              worktree - v jednom strome by si prepisovaly zdrojaky
#   ... -Check                 jen overi vzory (kazdy Old v souboru presne
#                              jednou), nic neprelozi ani nezmeni - trva sekundy
#
# Trva 5-20 s na mutaci (preklad testovaciho projektu; zmena sdilene hlavicky
# prelozi vetsinu testu). Kdy co poustet, rika CLAUDE.md ("Mutations are
# written always, run rarely"): -Check u kazde polozky, mutace jedne casti pred
# jeji velkou prestavbou, vsechny po velkem updatu nebo pred milnikem.
# Navratovy kod 0 = vsechny mutace zachyceny a puvodni kod prochazi
# (s -Check: vsechny vzory plati).
#
# Pridani mutace: novy zaznam do $mutations. Kazda uprava (Old -> New) musi mit
# Old v souboru PRESNE JEDNOU; mutace smi mit vic uprav tehoz souboru (Edits).
# Volit chyby, ktere by clovek opravdu mohl udelat (prohozene poradi, zapomenuty
# krok, opacny smer), ne nahodny sum - a pokud mozno takove, ktere odhali jen
# ten test, kvuli kteremu mutace vznikla.
#
# Skript musi zustat cisty ASCII: Windows PowerShell 5.1 cte .ps1 bez BOM jako ANSI.
param(
    [string[]]$Filter = @(),
    [ValidatePattern("^[1-9][0-9]*/[1-9][0-9]*$")] [string]$Part = "1/1",
    [switch]$List,
    [switch]$Check,
    [ValidateSet("Debug", "Release")] [string]$Config = "Debug",
    [int]$TimeoutSeconds = 400,
    [int]$BuildTimeoutSeconds = 600,
    [string]$MSBuild = "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe"
)

$ErrorActionPreference = "Stop"

$core = "GLibpp\src\Engine\Core"
$tripleBuffer = "$core\Datastruct\ZeroAllocTripleBuffer.h"
$history = "$core\Datastruct\ZeroAllocStateHistory.h"
$mailbox = "$core\Datastruct\AtomicMailbox.h"
$runState = "$core\RunState.h"
$registry = "$core\Datastruct\StableRegistry.h"
$handle = "$core\Datastruct\Handle.h"
$snapshot = "GLibpp\src\Engine\Render\SnapshotInterpolation.h"
$submit = "GLibpp\src\Engine\Render\DrawListSubmit.h"
$timeManager = "GLibpp\src\Engine\Core\TimeManager.h"
$telemetry = "GLibpp\src\Engine\Core\Telemetry.h"
$bounds = "GLibpp\src\Engine\Geometry\Bounds.h"
$resources = "GLibpp\src\Engine\Assets\ResourceManager.h"
$shaderTexturedLit = "GLibpp\src\Engine\Render\Backend\Common\Shaders\ShaderTexturedLit.h"
$fog = "GLibpp\src\Engine\Render\Fog.h"
$fogged = "GLibpp\src\Engine\Render\Backend\Common\Shaders\Fogged.h"
$meshModifier = "GLibpp\src\Engine\Geometry\MeshModifier.h"
$smoothLambert = "GLibpp\src\Engine\Render\Backend\Common\Shaders\ShaderSmoothLambert.h"
$projectVertex = "GLibpp\src\Engine\Render\Backend\Common\ProjectVertex.h"
$projectAxes = "GLibpp\src\Engine\Render\Backend\Common\ProjectAxes.h"
$vertexNormal = "GLibpp\src\Engine\Render\Backend\Common\VertexNormal.h"
$vertexProgram = "GLibpp\src\Engine\Assets\VertexProgram.h"
$vertexEarth = "Examples\Svet\src\VertexEarthCurvature.h"
$frameRate = "$core\FrameRateWindow.h"
$logicSnapshot = "GLibpp\src\Engine\Render\LogicSnapshot.h"
$source = "GLibpp\src\Engine\Render\DrawListSource.h"
$drawCommand = "GLibpp\src\Engine\Render\DrawCommand.h"
$demoGame = "Examples\Auto\src\DemoGame.h"
$orbitLook = "Examples\Auto\src\OrbitLook.h"
$bicycle = "GLibpp\src\Engine\Physics\Bicycle\BicycleModel.h"
$collisionWorld = "GLibpp\src\Engine\Physics\Collision\CollisionWorld.h"
$taskSystem = "GLibpp\src\Engine\Core\TaskSystem.h"
$collisionWorldCpp = "GLibpp\src\Engine\Physics\Collision\CollisionWorld.cpp"
$character = "GLibpp\src\Engine\Physics\Collision\Character.cpp"
$sphereMotion = "GLibpp\src\Engine\Physics\Collision\SphereMotion.cpp"
$triangleGeometry = "GLibpp\src\Engine\Physics\Collision\TriangleGeometry.h"
$car = "Examples\Auto\src\Car.h"
$camera = "GLibpp\src\Engine\Geometry\Camera.h"
$freeLook = "GLibpp\src\Engine\Geometry\FreeLook.h"
$framePipeline = "GLibpp\src\Engine\Render\FramePipeline.h"
$buttonStates = "GLibpp\src\Engine\Input\ButtonStates.h"
$keyboard = "GLibpp\src\Engine\Input\Keyboard\Keyboard.h"
$mouse = "GLibpp\src\Engine\Input\Mouse\Mouse.h"
$objLoader = "GLibpp\src\Engine\Assets\ObjLoader.cpp"
$glmesh = "GLibpp\src\Engine\Assets\GlmeshLoader.cpp"
$assetLoader = "GLibpp\src\Engine\Assets\AssetLoader.h"
$mouseLook = "GLibpp\src\Platform\Win32\Window\MouseLook.h"
$spsc = "GLibpp\src\Engine\Core\Datastruct\SpscQueue.h"
$textureStreaming = "GLibpp\src\Engine\Render\TextureStreaming.h"
$meshStreaming = "GLibpp\src\Engine\Render\MeshStreaming.h"
$overlayPixel = "GLibpp\src\Engine\Render\Backend\Common\OverlayPixel.h"
$overlayTiles = "GLibpp\src\Engine\Render\Backend\Common\OverlayTiles.h"
$frameMeasurement = "GLibpp\src\Engine\Core\FrameMeasurement.h"
$gameConsole = "GLibpp\src\Engine\Host\GameConsole.h"
$consoleLog = "GLibpp\src\Engine\Host\ConsoleLog.h"
$fpsCounter = "GLibpp\src\Engine\Render\FpsCounter.h"
$drawingState = "GLibpp\src\Engine\Render\DrawingState.h"
$texturedLit = "GLibpp\src\Engine\Render\Backend\Common\Shaders\ShaderTexturedLit.h"
$fragmentShader = "GLibpp\src\Engine\Render\Backend\Common\Shaders\FragmentShader.h"
$controllerState = "GLibpp\src\Engine\Input\Controller\ControllerState.h"
$axisMapping = "GLibpp\src\Engine\Input\Controller\AxisMapping.h"
$wheelProfiles = "GLibpp\src\Engine\Input\Controller\WheelProfiles.h"
$racingWheel = "GLibpp\src\Engine\Input\Controller\RacingWheel.h"
$controllerSession = "GLibpp\src\Engine\Input\Controller\ControllerSession.h"
$joyState = "GLibpp\src\Platform\Win32\Input\DirectInputJoyState.h"
$gameLogic = "GLibpp\src\Engine\Host\GameLogic.h"
$logicPipeline = "GLibpp\src\Engine\Host\LogicPipeline.h"
$monitorSelect = "GLibpp\src\Platform\Win32\Window\MonitorSelect.h"
$hostRun = "GLibpp\src\Engine\Host\Host.h"
$gameWorld = "GLibpp\src\Engine\Host\GameWorld.h"
$hostPlatform = "GLibpp\src\Engine\Host\HostPlatform.h"
$renderSession = "GLibpp\src\Engine\Host\RenderSession.h"
$ownedThread = "GLibpp\src\Engine\Host\OwnedThread.h"
$mesh = "GLibpp\src\Engine\Geometry\MeshData.h"
$meshFactory = "GLibpp\src\Engine\Geometry\MeshFactory.cpp"
$lambert = "GLibpp\src\Engine\Render\Backend\Common\Shaders\ShaderLambert.h"
$handleMap = "$core\Datastruct\HandleMap.h"
$meshResidency = "GLibpp\src\Engine\Render\Backend\Common\MeshResidency.h"
$backendDib = "GLibpp\src\Engine\Render\Backend\DIB\BackendDIB.h"
$backendGl = "GLibpp\src\Engine\Render\Backend\OpenGL\BackendGL.h"
$geometryGl = "GLibpp\src\Engine\Render\Backend\OpenGL\GeometryPipelineGL.h"
$shaderGl = "GLibpp\src\Engine\Render\Backend\OpenGL\ShaderSourceGL.h"
$glslMeshCommon = "GLibpp\src\Engine\Render\Backend\OpenGL\Shaders\MeshCommon.glsl"
$glslMeshGeometry = "GLibpp\src\Engine\Render\Backend\OpenGL\Shaders\MeshGeometry.glsl"
$glslMeshVertex = "GLibpp\src\Engine\Render\Backend\OpenGL\Shaders\Mesh.vert"
$glslMeshFragment = "GLibpp\src\Engine\Render\Backend\OpenGL\Shaders\Mesh.frag"
$glslTriangleCount = "GLibpp\src\Engine\Render\Backend\OpenGL\Shaders\TriangleCount.comp"
$glslDepthGrayFragment = "GLibpp\src\Engine\Render\Backend\OpenGL\Shaders\DepthGray.frag"
$glslEarth = "Examples\Svet\src\VertexEarthCurvature.glsl"
$meshGl = "GLibpp\src\Engine\Render\Backend\OpenGL\MeshGL.h"
$textureGl = "GLibpp\src\Engine\Render\Backend\OpenGL\TextureGL.h"
$vertexProgramsGl = "GLibpp\src\Engine\Render\Backend\OpenGL\VertexProgramsGL.h"
$counterGl = "GLibpp\src\Engine\Render\Backend\OpenGL\TriangleCounterGL.h"
$targetGl = "GLibpp\src\Engine\Render\Backend\OpenGL\RenderTargetGL.h"
$glApi = "GLibpp\src\Engine\Render\Backend\OpenGL\GLApi.h"
$contextWgl = "GLibpp\src\Platform\Win32\OpenGL\ContextWGL.h"
$backendD3D12 = "GLibpp\src\Engine\Render\Backend\D3D12\BackendD3D12.h"
$queueD3D12 = "GLibpp\src\Engine\Render\Backend\D3D12\CommandQueueD3D12.h"
$geometryD3D12 = "GLibpp\src\Engine\Render\Backend\D3D12\GeometryPipelineD3D12.h"
$meshD3D12 = "GLibpp\src\Engine\Render\Backend\D3D12\MeshD3D12.h"
$meshMemoryD3D12 = "GLibpp\src\Engine\Render\Backend\D3D12\MeshMemoryD3D12.h"
$memoryD3D12 = "GLibpp\src\Engine\Render\Backend\D3D12\UploadMemoryD3D12.h"
$textureD3D12 = "GLibpp\src\Engine\Render\Backend\D3D12\TextureD3D12.h"
$apiD3D12 = "GLibpp\src\Engine\Render\Backend\D3D12\D3D12Api.h"
$textureUploaderD3D12 = "GLibpp\src\Engine\Render\Backend\D3D12\TextureUploaderD3D12.h"
$meshUploaderD3D12 = "GLibpp\src\Engine\Render\Backend\D3D12\MeshUploaderD3D12.h"
$uploadQueueD3D12 = "GLibpp\src\Engine\Render\Backend\D3D12\UploadQueueD3D12.h"
$mipmapsD3D12 = "GLibpp\src\Engine\Render\Backend\D3D12\MipmapsD3D12.h"
$viewsD3D12 = "GLibpp\src\Engine\Render\Backend\D3D12\ResourceViewsD3D12.h"
$counterD3D12 = "GLibpp\src\Engine\Render\Backend\D3D12\TriangleCounterD3D12.h"
$hlslMeshGeometry = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshGeometry.hlsli"
$hlslCount = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\TriangleCount.hlsli"
$hlslDepthGray = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\DepthGray.ps.hlsl"
$hlslMeshCommon = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshCommon.hlsli"
$hlslMeshVertex = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshVertex.hlsli"
$hlslMeshPixel = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\Mesh.ps.hlsl"
$hlslAxisVertex = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\Axis.vs.hlsl"
$hlslEarth = "Examples\Svet\src\VertexEarthCurvature.hlsl"
$drawConstants = "GLibpp\src\Engine\Render\Backend\Common\DrawConstants.h"
$targetD3D12 = "GLibpp\src\Engine\Render\Backend\D3D12\RenderTargetD3D12.h"
$renderer = "GLibpp\src\Engine\Render\Renderer.h"
$backendChoice = "GLibpp\src\Engine\Host\BackendChoice.h"
$appConfig = "Examples\Auto\src\AppConfig.h"
$rasterizer = "GLibpp\src\Engine\Render\Backend\DIB\RasterizerDIB.h"
$alphaTested = "GLibpp\src\Engine\Render\Backend\Common\Shaders\AlphaTested.h"
$presenterGdi = "GLibpp\src\Platform\Win32\Window\PresenterGDI.h"
$presentPacing = "GLibpp\src\Platform\Win32\Window\PresentPacing.h"
$presenterChoice = "GLibpp\src\Engine\Host\PresenterChoice.h"
$hostOptions = "GLibpp\src\Engine\Host\HostOptions.h"
$geometryDib = "GLibpp\src\Engine\Render\Backend\DIB\GeometryPipelineDIB.h"
$targetDib = "GLibpp\src\Engine\Render\Backend\DIB\RenderTargetDIB.h"
$residencyDib = "GLibpp\src\Engine\Render\Backend\DIB\ResidencyDIB.h"
$depthToGray = "GLibpp\src\Engine\Render\Backend\DIB\DepthToGray.h"
$shaderTextured = "GLibpp\src\Engine\Render\Backend\Common\Shaders\ShaderTextured.h"
$shaderBilinear = "GLibpp\src\Engine\Render\Backend\Common\Shaders\ShaderTexturedBilinear.h"
$shaderAniso = "GLibpp\src\Engine\Render\Backend\Common\Shaders\ShaderTexturedAniso.h"
$ripMap = "GLibpp\src\Engine\Render\RipMap.h"
$mtx4 = "GLibpp\src\Math\Mtx4.cpp"
$vec4 = "GLibpp\src\Math\Vec4.cpp"
$quaternion = "GLibpp\src\Math\Quaternion.h"
$valueNoise = "GLibpp\src\Math\ValueNoise.h"
$utf8 = "GLibpp\src\Engine\Core\Utf8.h"
$utf8Path = "GLibpp\src\Engine\Core\Utf8Path.h"
$commandLine = "GLibpp\src\Platform\Win32\CommandLineWin32.h"
$fatalError = "GLibpp\src\Platform\Win32\FatalErrorWin32.h"
$guardedBackend = "GLibpp\src\Engine\Render\Backend\Common\GuardedBackend.h"
$backendDefaults = "GLibpp\src\Engine\Render\Backend\Common\BackendDefaults.h"
$renderBackend = "GLibpp\src\Engine\Render\Backend\Common\RenderBackend.h"
$clip = "GLibpp\src\Engine\Render\Backend\Common\ClipTriangle.h"
$log = "GLibpp\src\Engine\Core\Log.h"
$logWriter = "GLibpp\src\Engine\Core\LogWriter.h"
$logConsole = "GLibpp\src\Platform\Win32\LogConsoleWin32.h"
$sleeperWin32 = "GLibpp\src\Platform\Win32\SleeperWin32.h"
$keymapWin32 = "GLibpp\src\Platform\Win32\Input\KeymapWin32.h"
$contract = "GLibpp\src\Engine\Core\Contract.h"
$resourceManager = "GLibpp\src\Engine\Assets\ResourceManager.h"
$staticSet = "GLibpp\src\Engine\Assets\StaticSet.h"

$mutations = @(
    @{ Name = "kolem auta: mys otaci na druhou stranu"; File = $orbitLook; Edits = @(
        @{ Old = 'const float sinYaw = std::sin(yaw);'
           New = 'const float sinYaw = -std::sin(yaw);' }) },

    @{ Name = "kolem auta: mys nahoru pohled sklopi"; File = $orbitLook; Edits = @(
        @{ Old = 'pitch += static_cast<float>(motionY)'
           New = 'pitch -= static_cast<float>(motionY)' }) },

    @{ Name = "kolem auta: navrat se nespusti"; File = $orbitLook; Edits = @(
        @{ Old = 'if (idle <= kReturnDelay)
        {
            return;
        }'
           New = 'return;' }) },

    @{ Name = "kolem auta: navrat zacne hned"; File = $orbitLook; Edits = @(
        @{ Old = '        if (idle <= kReturnDelay)
        {
            return;
        }'
           New = '' }) },

    @{ Name = "kolem auta: navrat se rozjede naplno hned"; File = $orbitLook; Edits = @(
        @{ Old = '(std::min)((idle - kReturnDelay) / kReturnRamp, 1.0f)'
           New = '1.0f' }) },

    @{ Name = "kolem auta: navrat jde delsi cestou"; File = $orbitLook; Edits = @(
        @{ Old = 'yaw = std::remainder(turned, kTwoPi);'
           New = 'yaw = turned; (void)kTwoPi;' }) },

    @{ Name = "kolem auta: pohyb mysi odpocet nevynuluje"; File = $orbitLook; Edits = @(
        @{ Old = '            idle = 0.0f;
            return;'
           New = '            return;' }) },

    @{ Name = "kolem auta: kamera klesne pod zem"; File = $orbitLook; Edits = @(
        @{ Old = 'std::clamp(base + pitch, lowest, highest)'
           New = '(std::min)(base + pitch, kMaxElevation); (void)lowest; (void)highest' }) },

    @{ Name = "kolem auta: kamera prejede pres vrchol"; File = $orbitLook; Edits = @(
        @{ Old = 'std::clamp(base + pitch, lowest, highest)'
           New = '(std::max)(base + pitch, kMinElevation); (void)lowest; (void)highest' }) },

    @{ Name = "kolem auta: za mezi se nabira dalsi pohyb"; File = $orbitLook; Edits = @(
        @{ Old = 'pitch = elevation - base;'
           New = '' }) },

    @{ Name = "kolem auta: odchylka se nevynuluje"; File = $orbitLook; Edits = @(
        @{ Old = '        if (std::fabs(yaw) < 1e-3f && std::fabs(pitch) < 1e-3f)
        {
            yaw = 0.0f;
            pitch = 0.0f;
        }'
           New = '' }) },

    @{ Name = "kolem auta: otaci se i bez zamceneho kurzoru"; File = $demoGame; Edits = @(
        @{ Old = 'mouse.isLocked() ? mouse.motionX() : 0'
           New = 'mouse.motionX()' }) },

    @{ Name = "kolem auta: sledovani se dotahuje od pootocene kamery"; File = $demoGame; Edits = @(
        @{ Old = 'scene.followPosition = Lerp(scene.followPosition, desired, alpha);'
           New = 'scene.followPosition = Lerp(scene.camera.position.rounded(), desired, alpha);' }) },

    @{ Name = "kolem auta: kamera nad mezi poskoci"; File = $orbitLook; Edits = @(
        @{ Old = 'std::clamp(base + pitch, lowest, highest)'
           New = 'std::clamp(base + pitch, kMinElevation, kMaxElevation); (void)lowest; (void)highest' }) },

    @{ Name = "kolem auta: sledovani po startu zacina v pocatku"; File = $demoGame; Edits = @(
        @{ Old = 'scene.followPosition = scene.camera.position.rounded();'
           New = '' }) },

    @{ Name = "sada: obalka bunky jen z prvniho objektu"; File = $staticSet; Edits = @(
        @{ Old = '            for (size_t i = first + 1; i < last; ++i)
            {
                grow(box, entries[i].world.min, entries[i].world.max);
            }'
           New = '' }) },

    @{ Name = "sada: obalka objektu bez jeho transformace"; File = $staticSet; Edits = @(
        @{ Old = 'const Vec4 corner = model * Geometry::boundsCorner(local, i);'
           New = 'const Vec4 corner = Geometry::boundsCorner(local, i);' }) },

    @{ Name = "sada: objekt s neplatnou polohou se zahazuje s bunkou"; File = $staticSet; Edits = @(
        @{ Old = '                if (!finite || !affine)
                {
                    return Geometry::MeshBounds{};   // obalka by neplatila
                }'
           New = '(void)finite; (void)affine;' }) },

    @{ Name = "sada: neafinni model se pocita do obalky"; File = $staticSet; Edits = @(
        @{ Old = 'const bool affine = corner.w == 1.0f;'
           New = 'const bool affine = true;' }) },

    @{ Name = "sada: sada se nerozdeli na bunky"; File = $staticSet; Edits = @(
        @{ Old = 'if (last - first <= target)'
           New = 'if (last - first <= entries.size())' }) },

    @{ Name = "sada: bunky se deli bez ohledu na polohu"; File = $staticSet; Edits = @(
        @{ Old = 'if (centerA != centerB)'
           New = 'if (false && centerA != centerB)' }) },

    @{ Name = "sada: mesh a material se do useku neseskupi"; File = $staticSet; Edits = @(
        @{ Old = 'return std::tie(a.run, a.cell, a.source) < std::tie(b.run, b.cell, b.source);'
           New = 'return std::tie(a.cell, a.source) < std::tie(b.cell, b.source);' }) },

    @{ Name = "sada: material neni soucasti useku"; File = $staticSet; Edits = @(
        @{ Old = 'material.index, material.generation, phase);'
           New = '0u, 0u, phase);' }) },

    @{ Name = "sada: nejdelsi usek se nepocita"; File = $staticSet; Edits = @(
        @{ Old = 'largestRun = (std::max)(largestRun, itemsInRun);'
           New = '' }) },

    @{ Name = "sada: koule kolem objektu ma mensi polomer"; File = $staticSet; Edits = @(
        @{ Old = 'std::sqrt(halfX * halfX + halfY * halfY + halfZ * halfZ)'
           New = 'halfX' }) },

    @{ Name = "sada: instance bez meshe se nevynecha"; File = $staticSet; Edits = @(
        @{ Old = '                if (mesh == MESH_HANDLE_INVALID)
                {
                    continue;
                }'
           New = '' }) },

    @{ Name = "sada: viditelnost bunek je obracena"; File = $submit; Edits = @(
        @{ Old = 'visible[c] || !cells.outsideWorld(placedBounds(set.cells[c]));'
           New = 'visible[c] || cells.outsideWorld(placedBounds(set.cells[c]));' }) },

    @{ Name = "sada: objekty viditelne bunky se neorezavaji"; File = $submit; Edits = @(
        @{ Old = '|| (cull && !shadows && culling.outside(model, bounds)) || beyond('
           New = '|| beyond(' }) },
    @{ Name = "sada: bunka na kraji zaberu se neorezava"; File = $submit; Edits = @(
        @{ Old = 'whole[c] = visible[c] && Geometry::boundsInsideClip(drawingState.getViewProjection(), placedBounds(set.cells[c]));'
           New = 'whole[c] = visible[c];' }) },

    @{ Name = "sada: rozsah vzdalenosti polozky se ignoruje"; File = $submit; Edits = @(
        @{ Old = 'if (outOfRange(model, shadows ? item->casterRange : item->range)'
           New = 'if (false' }) },

    @{ Name = "sada: rozsah vzdalenosti pruhledne polozky se ignoruje"; File = $submit; Edits = @(
        @{ Old = 'if (outOfRange(model, item.range)'
           New = 'if (false' }) },

    @{ Name = "sada: rozsah vzdalenosti nepatri dolni hranice"; File = "GLibpp\src\Engine\Assets\StaticSet.h"; Edits = @(
        @{ Old = 'return distanceSquared >= from &&'
           New = 'return distanceSquared > from &&' }) },

    @{ Name = "sada: rozsah vzdalenosti casti je jen z prvni polozky"; File = "GLibpp\src\Engine\Assets\StaticSet.h"; Edits = @(
        @{ Old = 'void join(const Range& other)
            {
                from = (std::min)(from, other.from);
                to = (std::max)(to, other.to);
            }'
           New = 'void join(const Range&) {  }' }) },

    @{ Name = "sada: rozsah vzdalenosti casti bez polomeru pocatku"; File = $submit; Edits = @(
        @{ Old = 'const float radius = origins.radius + slack;'
           New = 'const float radius = slack;' }) },

    @{ Name = "sada: rozsah vzdalenosti casti ma prohozene meze"; File = $submit; Edits = @(
        @{ Old = 'reach[part.cell].nearest >= range.to'
           New = 'reach[part.cell].nearest >= range.from' }) },

    @{ Name = "pohyb textury: cas z draw listu se nepouzije"; File = $submit; Edits = @(
        @{ Old = 'material.motion.at(motionTime)'
           New = 'material.motion.at(0.0)' }) },

    @{ Name = "pohyb textury: obrazky jen z prvniho radku"; File = "GLibpp\src\Engine\Assets\TextureMotion.h"; Edits = @(
        @{ Old = 'v += row / rows;'
           New = '' }) },

    @{ Name = "pohyb textury: DIB neposouva V orezaneho trojuhelnika"; File = "GLibpp\src\Engine\Render\Backend\DIB\GeometryPipelineDIB.h"; Edits = @(
        @{ Old = 'mesh.uvs[2 * idx[k] + 1] + out.uvOffset.v'
           New = 'mesh.uvs[2 * idx[k] + 1]' }) },

    @{ Name = "sada: usek kresli materialem predchoziho"; File = $submit; Edits = @(
        @{ Old = 'bindMaterial(material, run.motionPhase);'
           New = '' }) },

    @{ Name = "sada: davkuje se i bez hloubky a dratene modely"; File = $submit; Edits = @(
        @{ Old = 'const bool single = material.wireframe || drawingState.depthbufferHandle == TARGET_INVALID || arenaCapacity == 0;'
           New = 'const bool single = arenaCapacity == 0;' }) },

    @{ Name = "sada: plna arena zahodi zbytek davky"; File = $submit; Edits = @(
        @{ Old = '{
                                sendBatch(run.mesh, arena, count);'
           New = '{' }) },

    @{ Name = "sada: pripravena arena se nepouzije"; File = $submit; Edits = @(
        @{ Old = 'const bool ownArena = state.staticArenaCapacity > batchArenaCapacity;'
           New = 'const bool ownArena = false;' }) },

    @{ Name = "sada: cizi handle sady se nenahlasi"; File = $submit; Edits = @(
        @{ Old = '                else if (!(set == Assets::STATIC_SET_HANDLE_INVALID))
                {
                    r.misuse(SubmitMisuse::UnknownStaticSet, set);
                }'
           New = '' }) },

    @{ Name = "sada: snimek nepripravi arenu pro sady"; File = $framePipeline; Edits = @(
        @{ Old = 'submitState.reserveStaticArena(resources.staticSetLargestRun());'
           New = '' }) },

    @{ Name = "sada: registrace nekontroluje mesh a material"; File = $resourceManager; Edits = @(
        @{ Old = 'if (rejected(!valid, Misuse::InvalidStaticInstance, "staticSetRegister"))
            {
                return STATIC_SET_HANDLE_INVALID;
            }'
           New = '(void)valid;' }) },

    @{ Name = "sada: registrace jde i po freeze"; File = $resourceManager; Edits = @(
        @{ Old = '            if (rejected(isFrozen(), Misuse::AfterFreeze, "staticSetRegister"))
            {
                return STATIC_SET_HANDLE_INVALID;
            }'
           New = '' }) },

    @{ Name = "sada: zmena zapeceneho meshe se nehlasi"; File = $resourceManager; Edits = @(
        @{ Old = '(void)rejected(baked, Misuse::BakedMeshChanged, "meshGetDynamic");'
           New = '(void)baked;' }) },

    @{ Name = "simulace: publikuje se obraz s casem posledniho pouziti snimku"; File = $logicSnapshot; Edits = @(
        @{ Old = "    out.tickTime = tickTime;`n`n    if constexpr"
           New = "    if constexpr" }) },

    @{ Name = "simulace: obraz se nezapise"; File = $logicPipeline; Edits = @(
        @{ Old = 'std::as_const(game).publishState(std::as_const(state), out.state);'
           New = '' }) },

    @{ Name = "simulace: snimek se po zapsani obrazu nedokonci"; File = $logicPipeline; Edits = @(
        @{ Old = 'Render::prepareSnapshot(out, std::as_const(game), tickTime, drawCommands);'
           New = '' }) },

    @{ Name = "simulace: obraz se zapise do noveho stavu, pamet snimku se zahodi"; File = $logicPipeline; Edits = @(
        @{ Old = 'std::as_const(game).publishState(std::as_const(state), out.state);'
           New = 'State fresh{}; std::as_const(game).publishState(std::as_const(state), fresh); out.state = std::move(fresh);' }) },

    @{ Name = "simulace: publishState se vola dvakrat"; File = $logicPipeline; Edits = @(
        @{ Old = 'std::as_const(game).publishState(std::as_const(state), out.state);'
           New = 'std::as_const(game).publishState(std::as_const(state), out.state); std::as_const(game).publishState(std::as_const(state), out.state);' }) },

    @{ Name = "simulace: koncept nechce publishState"; File = $gameLogic; Edits = @(
        @{ Old = '&& (!hasSimulation<Game> || SimulationSource<Game>)'
           New = '' }) },

    @{ Name = "simulace: koncept pusti publishState, ktery meni simulaci"; File = $gameLogic; Edits = @(
        @{ Old = 'const SimulationOf<Game>& simulation, typename Game::State& out)'
           New = 'SimulationOf<Game>& simulation, typename Game::State& out)' }) },

    @{ Name = "simulace: koncept pusti publishState, ktery meni hru"; File = $gameLogic; Edits = @(
        @{ Old = 'requires(const Game& constGame, const SimulationOf<Game>& simulation, typename Game::State& out)'
           New = 'requires(Game& constGame, const SimulationOf<Game>& simulation, typename Game::State& out)' }) },

    @{ Name = "simulace: koncept pusti publishState s navratovou hodnotou"; File = $gameLogic; Edits = @(
        @{ Old = '{ constGame.publishState(simulation, out) } -> std::same_as<void>;'
           New = 'constGame.publishState(simulation, out);' }) },

    @{ Name = "simulace: koncept pusti publishState do kopie"; File = $gameLogic; Edits = @(
        @{ Old = 'const typename Game::State& out)'
           New = 'const typename Game::State& out, int)' }) },

    @{ Name = "triple buffer: publish bez priznaku cerstvosti"; File = $tripleBuffer; Edits = @(
        @{ Old = 'dirty_idx.exchange(withFresh(producer_idx), std::memory_order_acq_rel)'
           New = 'dirty_idx.exchange(producer_idx, std::memory_order_acq_rel)' }) },

    @{ Name = "triple buffer: zapisovatel si necha buffer, ktery prave odevzdal"; File = $tripleBuffer; Edits = @(
        @{ Old = 'producer_idx = stripFresh(dirty_idx.exchange(withFresh(producer_idx), std::memory_order_acq_rel));'
           New = 'dirty_idx.store(withFresh(producer_idx), std::memory_order_release);' }) },

    @{ Name = "triple buffer: ctenar nesmaze priznak cerstvosti"; File = $tripleBuffer; Edits = @(
        @{ Old = 'dirty_idx.exchange(consumer_idx, std::memory_order_acq_rel)'
           New = 'dirty_idx.exchange(withFresh(consumer_idx), std::memory_order_acq_rel)' }) },

    @{ Name = "historie: vek pocitany opacnym smerem"; File = $history; Edits = @(
        @{ Old = 'return history[(head + slots - (age % slots)) % slots];'
           New = 'return history[(head + (age % slots)) % slots];' }) },

    @{ Name = "historie: ring se posouva opacnym smerem"; File = $history; Edits = @(
        @{ Old = 'head = (head + 1) % slots;'
           New = 'head = (head + slots - 1) % slots;' }) },

    @{ Name = "historie: size() neni omezena kapacitou"; File = $history; Edits = @(
        @{ Old = 'if (count < slots)
        {
            ++count;
        }'
           New = '++count;' }) },

    @{ Name = "historie: nova historie se hlasi jako plna"; File = $history; Edits = @(
        @{ Old = 'size_t count = 0; // kolik'
           New = 'size_t count = N; // kolik' }) },

    @{ Name = "vyber stavu: hledani dvojice se zastavi obracene"; File = $snapshot; Edits = @(
        @{ Old = 'if (visualTime >= timeOfAge(age))'
           New = 'if (visualTime < timeOfAge(age))' }) },

    @{ Name = "vyber stavu: hledani nedojde k nejstarsi dvojici"; File = $snapshot; Edits = @(
        @{ Old = 'for (size_t age = 1; age + 1 < count; ++age)'
           New = 'for (size_t age = 1; age + 2 < count; ++age)' }) },

    @{ Name = "vyber stavu: alfa merena od novejsiho stavu"; File = $snapshot; Edits = @(
        @{ Old = '? (visualTime - timeOlder) / span'
           New = '? (timeOfAge(newer) - visualTime) / span' }) },

    @{ Name = "vyber stavu: alfa se neorezava"; File = $snapshot; Edits = @(
        @{ Old = 'SnapshotPair{ older, newer, std::clamp(raw, 0.0, 1.0), raw };'
           New = 'SnapshotPair{ older, newer, raw, raw };' }) },

    @{ Name = "vyber stavu: chybi ochrana proti deleni nulou"; File = $snapshot; Edits = @(
        @{ Old = 'const double raw = (span > 0.0)'
           New = 'const double raw = (span == span)' }) },

    @{ Name = "vyber stavu: stavy bez rozpeti - obracena volba"; File = $snapshot; Edits = @(
        @{ Old = ': (visualTime >= timeOlder ? 1.0 : 0.0);'
           New = ': (visualTime >= timeOlder ? 0.0 : 1.0);' }) },

    @{ Name = "vyber stavu: jediny stav se paruje se slotem bez stavu"; File = $snapshot; Edits = @(
        @{ Old = 'if (count < 2)
    {
        return SnapshotPair{};
    }'
           New = ';' }) },

    # puvodni chyba doslova: do vyberu sly vsechny sloty historie, i ty,
    # do kterych jeste zadny stav neprisel
    @{ Name = "vyber stavu: bere celou kapacitu historie, ne jen vlozene stavy"; File = $snapshot; Edits = @(
        @{ Old = 'const size_t count = history.size();'
           New = 'const size_t count = history.capacity();' }) },

    @{ Name = "draw list: klic davky ignoruje mesh"; File = $submit; Edits = @(
        @{ Old = 'if (!(draw.mesh == head.mesh) || !(draw.material == head.material))'
           New = 'if (!(draw.material == head.material))' }) },

    @{ Name = "draw list: klic davky porovnava jen index meshe, ne generaci"; File = $submit; Edits = @(
        @{ Old = 'if (!(draw.mesh == head.mesh) || !(draw.material == head.material))'
           New = 'if (draw.mesh.index != head.mesh.index || !(draw.material == head.material))' }) },

    @{ Name = "draw list: klic davky ignoruje material (i drat se slouci s plnymi)"; File = $submit; Edits = @(
        @{ Old = 'if (!(draw.mesh == head.mesh) || !(draw.material == head.material))'
           New = 'if (!(draw.mesh == head.mesh))' }) },

    @{ Name = "draw list: slucuje se i bez depth bufferu"; File = $submit; Edits = @(
        @{ Old = 'if (material.wireframe || drawingState.depthbufferHandle == TARGET_INVALID || batchArenaCapacity == 0)'
           New = 'if (material.wireframe || batchArenaCapacity == 0)' }) },

    @{ Name = "draw list: transformace nasobena obracene"; File = $drawCommand; Edits = @(
        @{ Old = 'c->drawMesh = { world * instance.localTransform,'
           New = 'c->drawMesh = { instance.localTransform * world,' }) },

    @{ Name = "draw list: cela davka ma barvu prvni instance"; File = $submit; Edits = @(
        @{ Old = 'batchArena[count++] = { draw.model, draw.color };'
           New = 'batchArena[count++] = { draw.model, head.color };' }) },

    @{ Name = "draw list: po davce se pokracuje hned za jejim prvnim commandem"; File = $submit; Edits = @(
        @{ Old = 'sendBatch(head.mesh, batchArena, count);
                return it;'
           New = 'sendBatch(head.mesh, batchArena, count);
                return first + 1;' }) },

    @{ Name = "draw list: davka neresi velikost areny"; File = $submit; Edits = @(
        @{ Old = '&& count < batchArenaCapacity; ++it)'
           New = '; ++it)' }) },

    @{ Name = "draw list: lokalni transformace instance se nepouzije"; File = $drawCommand; Edits = @(
        @{ Old = 'c->drawMesh = { world * instance.localTransform,'
           New = 'c->drawMesh = { world,' }) },

    @{ Name = "draw list: drateny model se kresli jako plny"; File = $submit; Edits = @(
        @{ Old = 'backend.drawMesh(drawingState, head.mesh, head.model, head.color, material.wireframe);'
           New = 'backend.drawMesh(drawingState, head.mesh, head.model, head.color, false);' }) },

    @{ Name = "draw list: SetDepthbuffer prepise framebuffer"; File = $submit; Edits = @(
        @{ Old = 'r.drawingState.depthbufferHandle = r.checkedTarget(c.target.target, SubmitMisuse::UnknownDepthbuffer);'
           New = 'r.drawingState.framebufferHandle = r.checkedTarget(c.target.target, SubmitMisuse::UnknownDepthbuffer);' }) },

    @{ Name = "draw list: SetFramebuffer prepise depth buffer"; File = $submit; Edits = @(
        @{ Old = 'r.drawingState.framebufferHandle = r.checkedTarget(c.target.target, SubmitMisuse::UnknownFramebuffer);'
           New = 'r.drawingState.depthbufferHandle = r.checkedTarget(c.target.target, SubmitMisuse::UnknownFramebuffer);' }) },

    @{ Name = "material: shader se nenavaze"; File = $submit; Edits = @(
        @{ Old = 'drawingState.fragmentShader = material.shader;'
           New = '' }) },

    @{ Name = "material: textura se nenavaze"; File = $submit; Edits = @(
        @{ Old = 'drawingState.texture = t;'
           New = '' }) },

    @{ Name = "material: navaze se jen pri zmene handlu"; File = $submit; Edits = @(
        @{ Old = 'bool debugTint = false;'
           New = 'bool debugTint = false; Assets::MaterialHandle lastBound{ 12345, 0 };' },
        @{ Old = "bindMaterial(material, phase);`n                const Culling culling(drawingState, *material.vertexShader);`n`n"
           New = 'if (!(head.material == lastBound)) { lastBound = head.material; bindMaterial(material, phase); } const Culling culling(drawingState, *material.vertexShader);' }) },

    @{ Name = "material: drat a kresleni bez hloubky material nenavazou"; File = $submit; Edits = @(
        @{ Old = "bindMaterial(material, phase);`n                const Culling culling(drawingState, *material.vertexShader);`n`n"
           New = 'if (!material.wireframe && drawingState.depthbufferHandle != TARGET_INVALID) bindMaterial(material, phase); const Culling culling(drawingState, *material.vertexShader);' }) },

    @{ Name = "material: teren dema se kresli Lambertem"; File = $demoGame; Edits = @(
        @{ Old = '.shader = FragmentShaderId::TexturedLit,
            .texture = terrainTexture,'
           New = '.shader = FragmentShaderId::Lambert,
            .texture = terrainTexture,' }) },

    @{ Name = "material: teren dema ma texturu panelu"; File = $demoGame; Edits = @(
        @{ Old = '.shader = FragmentShaderId::TexturedLit,
            .texture = terrainTexture,'
           New = '.shader = FragmentShaderId::TexturedLit,
            .texture = context.assets.texture("textures/tex.jpg"),' }) },

    @{ Name = "material: ram zrcadla dema je plny"; File = $demoGame; Edits = @(
        @{ Old = 'materialRegister({ .wireframe = true })'
           New = 'materialRegister({ .wireframe = false })' }) },

    @{ Name = "material: SetDebugTint nic nezapne"; File = $submit; Edits = @(
        @{ Old = 'r.debugTint = c.flag.enabled;'
           New = '' }) },

    @{ Name = "material: SetDebugTint nejde vypnout"; File = $submit; Edits = @(
        @{ Old = 'r.debugTint = c.flag.enabled;'
           New = 'r.debugTint = true;' }) },

    @{ Name = "draw list: prohozene radky dispatch tabulky (SetView a SetProjection)"; File = $submit; Edits = @(
        @{ Old = '&DrawListReplay::execSetView,
                &DrawListReplay::execSetProjection,'
           New = '&DrawListReplay::execSetProjection,
                &DrawListReplay::execSetView,' }) },

    @{ Name = "draw list: Clear maze jeste starou barvou"; File = $submit; Edits = @(
        @{ Old = 'r.drawingState.clearColor = c.clear.color;
                r.backend.clear(r.drawingState);'
           New = 'r.backend.clear(r.drawingState);
                r.drawingState.clearColor = c.clear.color;' }) },

    @{ Name = "draw list: zachyceni barvy bere depth buffer"; File = $submit; Edits = @(
        @{ Old = 'const TargetHandle source = r.drawingState.framebufferHandle;'
           New = 'const TargetHandle source = r.drawingState.depthbufferHandle;' }) },

    @{ Name = "draw list: zachyceni hloubky bere framebuffer"; File = $submit; Edits = @(
        @{ Old = 'const TargetHandle source = r.drawingState.depthbufferHandle;'
           New = 'const TargetHandle source = r.drawingState.framebufferHandle;' }) },

    @{ Name = "draw list: zachyceni nedorovna rozmer obrazu textury"; File = $submit; Edits = @(
        @{ Old = 'if (current.width == width && current.height == height)
                {
                    return destination;
                }'
           New = 'return destination;' }) },

    @{ Name = "draw list: zachyceni porovnava jen sirku"; File = $submit; Edits = @(
        @{ Old = 'if (current.width == width && current.height == height)'
           New = 'if (current.width == width)' }) },

    @{ Name = "draw list: zachyceni porovnava jen vysku"; File = $submit; Edits = @(
        @{ Old = 'if (current.width == width && current.height == height)'
           New = 'if (current.height == height)' }) },

    @{ Name = "draw list: zachyceni kopiruje i po neuspesne zmene rozmeru"; File = $submit; Edits = @(
        @{ Old = 'return resized;'
           New = 'return destination;' }) },

    @{ Name = "draw list: zachyceni barvy s prohozenym zdrojem a cilem"; File = $submit; Edits = @(
        @{ Old = 'r.backend.targetCopyColor(source, destination);'
           New = 'r.backend.targetCopyColor(destination, source);' }) },

    @{ Name = "draw list: zachyceni kopiruje texturu samu do sebe"; File = $submit; Edits = @(
        @{ Old = 'if (destination == source) [[unlikely]]'
           New = 'if (false)' }) },

    @{ Name = "draw list: zachyceni i do staticke textury"; File = $submit; Edits = @(
        @{ Old = 'if (!resources.textureGet(texture).dynamic) [[unlikely]]'
           New = 'if (false)' }) },

    @{ Name = "draw list: zachyceni neresi chybejici zdroj"; File = $submit; Edits = @(
        @{ Old = '                if (source == TARGET_INVALID)
                {
                    return TARGET_INVALID;
                }'
           New = '' }) },

    @{ Name = "draw list: zachyceni neresi texturu bez obrazu v backendu"; File = $submit; Edits = @(
        @{ Old = '                if (destination == TARGET_INVALID)
                {
                    return TARGET_INVALID;
                }'
           New = '' }) },

    @{ Name = "draw list: prohozene radky dispatch tabulky (CopyColor a CopyDepthGray)"; File = $submit; Edits = @(
        @{ Old = '&DrawListReplay::execCopyColor,
                &DrawListReplay::execCopyDepthGray,'
           New = '&DrawListReplay::execCopyDepthGray,
                &DrawListReplay::execCopyColor,' }) },

    @{ Name = "typ hry: stav nemusi byt trivialne kopirovatelny"; File = $source; Edits = @(
        @{ Old = '        std::is_trivially_copyable_v<typename Game::State>
        && (HasDraw'
           New = '        (HasDraw' }) },

    @{ Name = "typ hry: stav nemusi mit vychozi konstruktor"; File = $source; Edits = @(
        @{ Old = 'std::default_initializable<typename Game::State>
        && std::copyable<typename Game::State>'
           New = 'std::copyable<typename Game::State>' }) },

    @{ Name = "typ hry: stav nemusi jit priradit"; File = $source; Edits = @(
        @{ Old = '&& std::copyable<typename Game::State>'
           New = '' }) },

    @{ Name = "typ hry: spatny tvar kapacity draw listu projde"; File = $source; Edits = @(
        @{ Old = '
        && (HasDrawListCapacity<Game> || !MentionsDrawListCapacity<Game>)'
           New = '' }) },

    @{ Name = "typ hry: draw list jde kopirovat (stavba ho smi vzit hodnotou)"; File = $drawCommand; Edits = @(
        @{ Old = 'DrawList(const DrawList&) = delete;'
           New = 'DrawList(const DrawList& o) : DrawList(o.cap) {}' }) },

    @{ Name = "demo: panely v rozich se kresli v prostoru sveta"; File = $demoGame; Edits = @(
        @{ Old = 'out.setView(Mtx4::Identity());'
           New = '' }) },

    @{ Name = "demo: skryte panely se dal zachytavaji a kresli"; File = $demoGame; Edits = @(
        @{ Old = '        if (scene.panels)'
           New = '' }) },

    @{ Name = "demo: vzdalenost kamery bez mezi"; File = $demoGame; Edits = @(
        @{ Old = 'scene.followDistance = std::clamp(distance, kMinFollowDistance, kMaxFollowDistance);'
           New = 'scene.followDistance = distance;' }) },

    @{ Name = "demo: kolecko vzdalenost kamery nemeni"; File = $demoGame; Edits = @(
        @{ Old = 'forward * scene.followDistance'
           New = 'forward * 7.0f' }) },

    @{ Name = "demo: panely v rozich zahali mlha"; File = $demoGame; Edits = @(
        @{ Old = '        if (scene.fog != FogMode::None)
        {
            out.setFog(Color::Grayscale(clearGray), 0.0f);   // displeje mlha nezahali
        }'
           New = '           // displeje mlha nezahali' }) },

    @{ Name = "demo: panely v rozich - ram je na panelu hloubky"; File = $demoGame; Edits = @(
        @{ Old = 'out.drawMesh(rightCorner, objects.fbPanelFrame);'
           New = 'out.drawMesh(cornerPanel(scene.camera, aspect, -1.0f), objects.fbPanelFrame);' }) },

    @{ Name = "demo: kolecko pracuje obracene"; File = $demoGame; Edits = @(
        @{ Old = 'std::pow(0.9f, mouse.wheel())'
           New = 'std::pow(1.0f / 0.9f, mouse.wheel())' }) },

    @{ Name = "demo: skryte panely uz nejde ukazat"; File = $demoGame; Edits = @(
        @{ Old = 'scene.panels = !scene.panels;'
           New = 'scene.panels = false;' }) },

    @{ Name = "demo: zrcadlo a hloubka jsou v tomtez rohu"; File = $demoGame; Edits = @(
        @{ Old = 'const Mtx4 leftCorner = cornerPanel(scene.camera, aspectRatio, -1.0f);'
           New = 'const Mtx4 leftCorner = cornerPanel(scene.camera, aspectRatio, 1.0f);' }) },

    @{ Name = "demo: panely v rozich stoji daleko, scena je zakryje"; File = $demoGame; Edits = @(
        @{ Old = 'const float distance = 2.0f * camera.nearZ;'
           New = 'const float distance = 1.0f;' }) },

    @{ Name = "demo: panely v rozich nemaji pomer stran obrazu"; File = $demoGame; Edits = @(
        @{ Old = 'const float scaleX = kPanelPart * imageWidth / kPanelMeshSize;'
           New = 'const float scaleX = kPanelPart * imageHeight / kPanelMeshSize;' }) },

    @{ Name = "demo: prave predni kolo se kresli na miste leveho"; File = $demoGame; Edits = @(
        @{ Old = 'out.drawMesh(wheelFR, objects.wheelRight[part]);'
           New = 'out.drawMesh(wheelFL, objects.wheelRight[part]);' }) },

    @{ Name = "demo: prave zadni kolo je leve kolo"; File = $demoGame; Edits = @(
        @{ Old = 'out.drawMesh(wheelBR, objects.wheelRight[part]);'
           New = 'out.drawMesh(wheelBR, objects.wheelLeft[part]);' }) },

    @{ Name = "demo: prave kolo neni otocene ven"; File = $demoGame; Edits = @(
        @{ Old = 'part.localTransform = Mtx4::RotationY(GLibpp::Math::deg2rad(180.0f));'
           New = 'part.localTransform = Mtx4::Identity();' }) },

    @{ Name = "demo: polomer kola nesedi s modelem auta"; File = $car; Edits = @(
        @{ Old = 'model(0.384f, 2.800f, 1.965f,'
           New = 'model(0.6f, 2.800f, 1.965f,' }) },

    @{ Name = "demo: rozvor nesedi s modelem auta"; File = $car; Edits = @(
        @{ Old = 'model(0.384f, 2.800f, 1.965f,'
           New = 'model(0.384f, 3.0f, 1.965f,' }) },

    @{ Name = "demo: rozchod nesedi s modelem auta"; File = $car; Edits = @(
        @{ Old = 'model(0.384f, 2.800f, 1.965f,'
           New = 'model(0.384f, 2.800f, 1.7f,' }) },

    @{ Name = "kolize: pulky stromu na vlaknech sahaji na tytez uzly"; File = $collisionWorldCpp; Edits = @(
        @{ Old = 'const uint32_t right = left + nodeCount(half);'
           New = 'const uint32_t right = left + nodeCount(half) - 1;' }) },
    @{ Name = "kolize: pocet uzlu nepocita vetsi casti"; File = $collisionWorldCpp; Edits = @(
        @{ Old = 'const uint32_t leaves = parts + tooLarge;'
           New = 'const uint32_t leaves = parts;' }) },
    @{ Name = "ulohy: cekajici nepomaha"; File = $taskSystem; Edits = @(
        @{ Old = 'if (mine == system.waiting.rend())'
           New = 'if (true)' }) },
    @{ Name = "ulohy: vyjimka se ztrati"; File = $taskSystem; Edits = @(
        @{ Old = 'group.error = failure;'
           New = '' }) },
    @{ Name = "ulohy: po vyjimce se pokracuje"; File = $taskSystem; Edits = @(
        @{ Old = 'const bool wanted = !group.error;'
           New = 'const bool wanted = true;' }) },
    @{ Name = "ulohy: zanik skupiny neceka"; File = $taskSystem; Edits = @(
        @{ Old = 'system.changed.wait(lock, [this]() { return unfinished == 0; });'
           New = '' }) },
    @{ Name = "ulohy: zanik skupiny necha nezacate"; File = $taskSystem; Edits = @(
        @{ Old = 'if (mine == system.waiting.end())'
           New = 'if (true)' }) },
    @{ Name = "ulohy: ven jde posledni vyjimka"; File = $taskSystem; Edits = @(
        @{ Old = 'if (failure && !group.error)'
           New = 'if (failure)' }) },
    @{ Name = "ulohy: zahozena uloha se rusi pod zamkem"; File = $taskSystem; Edits = @(
        @{ Old = '                lock.unlock();
                dropped = nullptr;   // co uloha drzi, se rusi mimo zamek
                lock.lock();'
           New = '                dropped = nullptr;' }) },
    @{ Name = "ulohy: posledni kus chybi"; File = $taskSystem; Edits = @(
        @{ Old = 'begin < count; begin += size)'
           New = 'begin + size <= count; begin += size)' }) },
    @{ Name = "ulohy: kusy podle poctu vlaken"; File = $taskSystem; Edits = @(
        @{ Old = 'constexpr size_t kMostPieces = 256;'
           New = 'const size_t kMostPieces = threadCount();' }) },
    @{ Name = "hostitel: workerThreads se necte"; File = $gameWorld; Edits = @(
        @{ Old = 'settings.workerThreads > 0 ? settings.workerThreads : OS::physicalCoreCount()'
           New = 'OS::physicalCoreCount()' }) },
    @{ Name = "kolize: strom nenavstivi pravou polovinu"; File = $collisionWorld; Edits = @(
        @{ Old = 'waiting[waitingCount++] = node.first;
'
           New = '' }) },

    @{ Name = "kolize: dotaz neporovnava vysku uzlu"; File = $collisionWorld; Edits = @(
        @{ Old = '&& node.min[1] <= box.max.y && node.max[1] >= box.min.y'
           New = '&& node.min[1] <= box.max.y && node.max[1] >= box.max.y' }) },

    @{ Name = "kolize: dotaz vrati cely list bez kontroly"; File = $collisionWorldCpp; Edits = @(
        @{ Old = '            if (std::min({ a, b, c }) > boxMax[axis] || std::max({ a, b, c }) < boxMin[axis])'
           New = '            if (std::min({ a, b, c }) > boxMax[axis])' }) },

    @{ Name = "kolize: trojuhelniky bez plochy zustanou"; File = $collisionWorldCpp; Edits = @(
        @{ Old = 'if (!std::isfinite(doubleArea) || !(doubleArea > 0.0f))'
           New = 'if (!std::isfinite(doubleArea))' }) },

    @{ Name = "kolize: nekonecne trojuhelniky zustanou"; File = $collisionWorldCpp; Edits = @(
        @{ Old = 'if (!std::isfinite(doubleArea) || !(doubleArea > 0.0f))'
           New = 'if (doubleArea == 0.0f)' }) },

    @{ Name = "kolize: mesh se prida bez umisteni"; File = $collisionWorldCpp; Edits = @(
        @{ Old = 'placed.push_back(transform * position);'
           New = 'placed.push_back(position);' }) },

    @{ Name = "kolize: pole trojuhelniku se pokazde kopiruje"; File = $collisionWorldCpp; Edits = @(
        @{ Old = '        // bez reserve:'
           New = '        out.reserve(out.size() + mesh.indices.size() / 3);
        // bez reserve:' }) },

    @{ Name = "kolize: pad se do deleni kroku nepocita"; File = $character; Edits = @(
        @{ Old = 'std::max(horizontalLength(walk), result.fallSpeed * dt)'
           New = 'horizontalLength(walk)' }) },

    @{ Name = "kolize: rychlost padu bez stropu"; File = $character; Edits = @(
        @{ Old = 'result.fallSpeed = std::min(fallSpeedBefore + shape.gravity * dt, shape.maxFallSpeed);'
           New = 'result.fallSpeed = fallSpeedBefore + shape.gravity * dt;' }) },

    @{ Name = "kolize: rychlost padu po dopadu zustane"; File = $character; Edits = @(
        @{ Old = '                        if (state.grounded)
                        {
                            state.fallSpeed = 0.0f;
                        }
'
           New = '' }) },

    @{ Name = "kolize: telo se od sten neodsouva"; File = $character; Edits = @(
        @{ Old = 'feet = pushedOut(feet, before);'
           New = '' }) },

    @{ Name = "kolize: ze steny se odsouva na lic, ne odkud prisla"; File = $character; Edits = @(
        @{ Old = 'away = dot(normal, middle - triangle.a) < 0.0f ? normal * -1.0f : normal;'
           New = 'away = normal;' }) },

    @{ Name = "kolize: telo zacina u zeme, schod prekazi"; File = $character; Edits = @(
        @{ Old = '.low = feet.y + m_shape.stepHeight + radius,'
           New = '.low = feet.y + radius,' }) },

    @{ Name = "kolize: schod dolu je pad"; File = $character; Edits = @(
        @{ Old = 'state.grounded ? feet.y - m_shape.stepHeight : feet.y;'
           New = 'feet.y;' }) },

    @{ Name = "kolize: sklon svahu se nehlida"; File = $character; Edits = @(
        @{ Old = 'if (std::fabs(normal.y) >= m_standingUp)'
           New = 'if (true)' }) },

    @{ Name = "kolize: z prudkeho svahu se nesjizdi"; File = $character; Edits = @(
        @{ Old = 'feet.x += normal.x / flat * distance;'
           New = 'feet.x -= normal.x / flat * distance;' }) },

    @{ Name = "kolize: strop se nehlida"; File = $character; Edits = @(
        @{ Old = ' && deepestContact(moved.feet, moved.feet).depth <= depthBefore)'
           New = ')' }) },

    @{ Name = "kolize: zaporny cas projde"; File = $character; Edits = @(
        @{ Old = '!finiteState || dt < 0.0f ||'
           New = '!finiteState ||' }) },

    @{ Name = "kolize: zaporna rychlost padu projde"; File = $character; Edits = @(
        @{ Old = ' || state.fallSpeed < 0.0f)'
           New = ')' }) },

    @{ Name = "kolize: tvar s prilis prudkym svahem je platny"; File = $character; Edits = @(
        @{ Old = '
            && (stepHeight + radius) * std::cos(Math::deg2rad(maxSlope)) >= radius;'
           New = ';' }) },

    @{ Name = "kolize: dlouhy pohyb se nedeli"; File = $triangleGeometry; Edits = @(
        @{ Old = 'const float wanted = std::max(std::ceil(distance / longest), 1.0f);'
           New = 'const float wanted = 1.0f;' }) },

    @{ Name = "kolize: zbytek dlouheho pohybu se nezahodi"; File = $triangleGeometry; Edits = @(
        @{ Old = 'return { kMaxMotionSteps, longest / distance };'
           New = 'return { kMaxMotionSteps, 1.0f / float(kMaxMotionSteps) };' }) },

    @{ Name = "kolize: nejblizsi bod trojuhelniku nezna hranu bc"; File = $triangleGeometry; Edits = @(
        @{ Old = 'if (va <= 0.0f && d4 >= d3 && d5 >= d6)'
           New = 'if (false)' }) },

    @{ Name = "kolize: nizka prekazka se bere jako prudky svah"; File = $character; Edits = @(
        @{ Old = 'if (state.grounded && leadsToStep('
           New = 'if (false && leadsToStep(' }) },

    @{ Name = "kolize: schod se pozna i pod svahem"; File = $character; Edits = @(
        @{ Old = 'if (sweepSphere(m_world, m_feetRadius, liftedFoot, stride))'
           New = 'if (false)' }) },

    @{ Name = "kolize: zaklinena postava blika"; File = $character; Edits = @(
        @{ Old = ' || (lostGround && !canFall(moved));'
           New = ';' }) },

    @{ Name = "kolize: klouzani po svahu ma plnou tihu"; File = $character; Edits = @(
        @{ Old = 'return m_slideSteepness * m_slideSteepness;'
           New = 'return 1.0f;' }) },

    @{ Name = "kolize: draha: koule nezna hrany"; File = $sphereMotion; Edits = @(
        @{ Old = '                testEdge(triangle.b, triangle.c);
'
           New = '' }) },

    @{ Name = "kolize: draha: koule nezna rohy"; File = $sphereMotion; Edits = @(
        @{ Old = '                testCorner(triangle.a);
                testCorner(triangle.b);
                testCorner(triangle.c);
'
           New = '' }) },

    @{ Name = "kolize: draha: plocha jen z lice"; File = $sphereMotion; Edits = @(
        @{ Old = 'const Vec4 normal = side < 0.0f ? triangleNormal * -1.0f : triangleNormal;'
           New = 'const Vec4 normal = triangleNormal;' }) },

    @{ Name = "kolize: draha: vyhrava posledni naraz"; File = $sphereMotion; Edits = @(
        @{ Old = 'if (!m_nearest || fraction < m_nearest->fraction)'
           New = 'if (true)' }) },

    @{ Name = "kolize: draha: konci po prvnim useku"; File = $sphereMotion; Edits = @(
        @{ Old = 'if (sweep.nearest() && sweep.nearest()->fraction <= reached)'
           New = 'if (true)' }) },

    @{ Name = "kolize: draha: kdo se dotyka, nesmi ani ven"; File = $sphereMotion; Edits = @(
        @{ Old = '                    if (approaches)
'
           New = '                    if (true)
' }) },

    @{ Name = "kolize: draha: paprsek narazi do plochy, na ktere zacina"; File = $sphereMotion; Edits = @(
        @{ Old = '                    if (m_radius > 0.0f)
'
           New = '                    if (true)
' }) },

    @{ Name = "kolize: koule projde stenou, kdyz uz je za ni"; File = $sphereMotion; Edits = @(
        @{ Old = 'pushedOut(center + tried, center);'
           New = 'center + tried;' }) },

    @{ Name = "kolize: koule nehlida, jestli je kam"; File = $sphereMotion; Edits = @(
        @{ Old = 'if (deepestContact(moved, center).depth <= depthBefore && !sweepSphere(m_world, 0.0f, center, moved - center))'
           New = 'if (true)' }) },

    @{ Name = "kolize: koule si nenecha mezeru a zustane ve stene"; File = $sphereMotion; Edits = @(
        @{ Old = 'contact.away * (contact.depth + kSkin * m_radius);'
           New = 'contact.away * (contact.depth * 0.5f);' }) },

    @{ Name = "kolize: blizka rovina zapomene na sirku obrazu"; File = $camera; Edits = @(
        @{ Old = 'const float halfWidth = halfHeight * aspect;'
           New = 'const float halfWidth = halfHeight;' }) },

    @{ Name = "kolize: blizka rovina pocita jen se smerem dopredu"; File = $camera; Edits = @(
        @{ Old = 'return clearance / std::sqrt(1.0f + halfHeight * halfHeight + halfWidth * halfWidth);'
           New = 'return clearance;' }) },

    @{ Name = "kolize: na svah z mrizky se da vylezt po hranach"; File = $character; Edits = @(
        @{ Old = 'if (edge && (!ground.steep || ground.steep->height <= *edge + rounding))'
           New = 'if (edge)' }) },

    @{ Name = "kolize: zkouska padu zapomene sklon svahu"; File = $character; Edits = @(
        @{ Old = '                m_slideSteepness = slideBefore;   // byla to jen zkouska
'
           New = '' }) },

    @{ Name = "kolize: schod se pozna, i kdyz je za nim prudky svah"; File = $character; Edits = @(
        @{ Old = 'if (ground.standing && (!ground.steep || ground.steep->height <= *ground.standing + kSameHeight))'
           New = 'if (ground.standing)' }) },

    @{ Name = "kolize: siroke zkoseni schodu se nepozna"; File = $character; Edits = @(
        @{ Old = 'for (const float distance : { behindFeet, behindSlope })'
           New = 'for (const float distance : { behindFeet })' }) },

    @{ Name = "kolize: draha: hleda se jen kolem osy"; File = $sphereMotion; Edits = @(
        @{ Old = 'std::min(pieceStart.z, pieceEnd.z) - radius'
           New = 'std::min(pieceStart.z, pieceEnd.z)' }) },

    @{ Name = "kolize: draha: plocha je nekonecna"; File = $sphereMotion; Edits = @(
        @{ Old = 'if (outside > std::max(kOnSurface, roundingAt(touch)))'
           New = 'if (false)' }) },

    @{ Name = "kolize: vzdalenost bere posledni plochu, ne nejblizsi"; File = $collisionWorldCpp; Edits = @(
        @{ Old = 'nearest = std::min(nearest, detail::lengthOf(away));'
           New = 'nearest = detail::lengthOf(away);' }) },

    @{ Name = "kolize: na hrane steny se neda stat"; File = $character; Edits = @(
        @{ Old = 'else if (support->normal.y >= m_standingUp)'
           New = 'else if (false)' }) },

    @{ Name = "jizda: mrtva zona rychlosti v accelerate (Chyba-7)"; File = $bicycle; Edits = @(
        @{ Old = 'speed += dv;'
           New = 'speed += dv; if (fabs(speed) < 0.01f) speed = 0.0f;' }) },

    @{ Name = "jizda: brzda prestreli pres nulu"; File = $bicycle; Edits = @(
        @{ Old = 'if (fabs(speed) <= decrement)'
           New = 'if (false)' }) },

    @{ Name = "jizda: rejd bez dolni meze"; File = $bicycle; Edits = @(
        @{ Old = 'if (steerAngle < -params.maxSteerAngle)'
           New = 'if (false)' }) },

    @{ Name = "jizda: navrat rejdu prestreli pres nulu"; File = $bicycle; Edits = @(
        @{ Old = 'if (fabs(steerAngle) <= delta)'
           New = 'if (false)' }) },

    @{ Name = "jizda: ICR na opacne strane auta"; File = $bicycle; Edits = @(
        @{ Old = 'const Vec4 icr = position + left * icrDistance;'
           New = 'const Vec4 icr = position - left * icrDistance;' }) },

    @{ Name = "jizda: leva kola auta na -X, vpravo na obrazovce (Chyba-24)"; File = $car; Edits = @(
        @{ Old = ', wheelFrontLeft(model.params.wheelBase, model.params.wheelTrack * 0.5f)'
           New = ', wheelFrontLeft(model.params.wheelBase, -model.params.wheelTrack * 0.5f)' }) },

    @{ Name = "jizda: natoceni leveho kola pocitane pro prave (Chyba-24)"; File = $bicycle; Edits = @(
        @{ Old = 'return atan(params.wheelBase / (getIcr() - params.wheelTrack * 0.5f));'
           New = 'return atan(params.wheelBase / (getIcr() + params.wheelTrack * 0.5f));' }) },

    @{ Name = "jizda: vzdalenost zadniho leveho kola od ICR jako u praveho (Chyba-24)"; File = $bicycle; Edits = @(
        @{ Old = 'return fabs(getIcr() - params.wheelTrack * 0.5f);'
           New = 'return fabs(getIcr() + params.wheelTrack * 0.5f);' }) },

    @{ Name = "jizda: heading se v zatacce neotaci"; File = $bicycle; Edits = @(
        @{ Old = 'heading = (delta * heading).normalized();'
           New = '' }) },

    @{ Name = "jizda: interpolace modelu neinterpoluje rejd (Chyba-10)"; File = $bicycle; Edits = @(
        @{ Old = 'result.steerAngle = a.steerAngle + (b.steerAngle - a.steerAngle) * t;'
           New = 'result.steerAngle = a.steerAngle;' }) },

    @{ Name = "jizda: paprsek ICR i pri rovne jizde (Chyba-6)"; File = $car; Edits = @(
        @{ Old = '        if (!std::isfinite(icr))
        {
            return std::nullopt;
        }'
           New = '' }) },

    @{ Name = "jizda: interpolace auta nedopocita natoceni prednich kol"; File = $car; Edits = @(
        @{ Old = 'interpolated.wheelFrontLeft.steerAngle = interpolated.model.getSteerAngleLeft();'
           New = '' }) },

    @{ Name = "jizda: kola se v zatacce odvali jako na rovince"; File = $car; Edits = @(
        @{ Old = '// rovná jízda (icr = inf pri nulovem rejdu)
        if (!std::isfinite(icr))'
           New = '// rovná jízda (icr = inf pri nulovem rejdu)
        if (true)' }) },

    @{ Name = "jizda: otoceni kola se interpoluje bez zabaleni pres 2 pi"; File = $car; Edits = @(
        @{ Old = 'float dRoll = std::remainder(b.rollAngle - a.rollAngle, kTwoPi);'
           New = 'float dRoll = b.rollAngle - a.rollAngle;' }) },

    @{ Name = "jizda: kola v zatacce na zapornou stranu se toci pozpatku"; File = $car; Edits = @(
        @{ Old = 'const float turnSign = (icr > 0 ? +1.0f : -1.0f);'
           New = 'const float turnSign = 1.0f;' }) },

    @{ Name = "jizda: paprsek ICR na opacne strane auta"; File = $car; Edits = @(
        @{ Old = 'm.translate(icr, 0.0f, 0.0f);'
           New = 'm.translate(-icr, 0.0f, 0.0f);' }) },

    @{ Name = "jizda: Lerp kamery vede yaw dlouhou cestou"; File = $camera; Edits = @(
        @{ Old = 'const float yawChange = std::remainder(b.yaw - a.yaw, kTwoPi);'
           New = 'const float yawChange = b.yaw - a.yaw;' }) },

    @{ Name = "kamera: volny pohled zadany bodem misto smeru"; File = $freeLook; Edits = @(
        @{ Old = 'return Camera::along(position, forward(), Vec4'
           New = 'return Camera(position, position.rounded() + forward(), Vec4' }) },

    @{ Name = "kamera: matice pohledu pres bod pred kamerou"; File = $camera; Edits = @(
        @{ Old = 'return Mtx4::LookAlong(position.relativeTo(origin), direction, up);'
           New = 'return Mtx4::LookAt(position.rounded(), position.rounded() + direction, up);' }) },

    @{ Name = "kamera: smer po Lerp zaokrouhleny polohou"; File = $camera; Edits = @(
        @{ Old = '        direction = forward;'
           New = '        direction = (position.rounded() + forward) - position.rounded();' }) },

    @{ Name = "pocatek: matice telesa se neodecte"; File = "GLibpp\src\Engine\Render\DrawCommand.h"; Edits = @(
        @{ Old = 'if (!relocates) [[likely]]'
           New = 'if (true)' }) },

    @{ Name = "pocatek: bodove svetlo zustane ve svete"; File = "GLibpp\src\Engine\Render\DrawCommand.h"; Edits = @(
        @{ Old = 'light.position = WorldPosition(light.position).relativeTo(origin);'
           New = 'light.position = light.position;' }) },

    @{ Name = "pocatek: mlha zapomene na vysku pocatku"; File = "GLibpp\src\Engine\Render\DrawCommand.h"; Edits = @(
        @{ Old = 'static_cast<float>(base - origin.y)'
           New = 'base' }) },

    @{ Name = "pocatek: kamera od pocatku sveta"; File = "GLibpp\src\Engine\Render\DrawCommand.h"; Edits = @(
        @{ Old = 'setView(camera.calculateViewMatrix(origin));'
           New = 'setView(camera.calculateViewMatrix());' }) },

    @{ Name = "pocatek: dalsi snimek zdedi pocatek"; File = "GLibpp\src\Engine\Render\DrawCommand.h"; Edits = @(
        @{ Old = '            origin = {};
            relocates = false;'
           New = '' }) },

    @{ Name = "pocatek: osy zustanou ve svete"; File = "GLibpp\src\Engine\Render\DrawCommand.h"; Edits = @(
        @{ Old = 'relocate(c->drawAxis.world);'
           New = '' }) },

    @{ Name = "pocatek: pruhledna polozka sady zustane ve svete"; File = "GLibpp\src\Engine\Render\DrawListSubmit.h"; Edits = @(
        @{ Old = 'const Mtx4& model = placedModel(item.model, moved);'
           New = 'const Mtx4& model = item.model;' }) },

    @{ Name = "pocatek: pocatek pasem stinu se nezapamatuje"; File = "GLibpp\src\Engine\Render\DrawListSubmit.h"; Edits = @(
        @{ Old = 'r.state.shadowOriginBefore = now.getOrigin();'
           New = '' }) },

    @{ Name = "pocatek: kamera se zaokrouhli pred odectenim"; File = $camera; Edits = @(
        @{ Old = 'position.relativeTo(origin), direction, up);'
           New = 'WorldPosition(position.rounded()).relativeTo(origin), direction, up);' }) },

    @{ Name = "pocatek: Lerp kamery ve floatu"; File = $camera; Edits = @(
        @{ Old = 'result.position = Lerp(a.position, b.position, t);'
           New = 'result.position = Lerp(a.position.rounded(), b.position.rounded(), t);' }) },

    @{ Name = "pocatek: Lerp volneho pohledu ve floatu"; File = $freeLook; Edits = @(
        @{ Old = 'result.position = Lerp(a.position, b.position, t);'
           New = 'result.position = Lerp(a.position.rounded(), b.position.rounded(), t);' }) },

    @{ Name = "pocatek: stred meshe mimo mrizku"; File = "GLibpp\src\Engine\Geometry\MeshData.h"; Edits = @(
        @{ Old = 'std::round((low + high) * 0.5f / grid) * grid'
           New = 'std::round((low + high) * 0.5f)' }) },

    @{ Name = "pocatek: smi se menit uprostred seznamu"; File = "GLibpp\src\Engine\Render\DrawCommand.h"; Edits = @(
        @{ Old = 'const bool allowed = count == 0 && droppedCount == 0 && wanted.isFinite();'
           New = 'const bool allowed = wanted.isFinite();' }) },

    @{ Name = "pocatek: poloha v double se zaokrouhli"; File = "GLibpp\src\Engine\Render\DrawCommand.h"; Edits = @(
        @{ Old = 'static_cast<float>(at.x - origin.x + model->at(0, 3))'
           New = 'static_cast<float>(at.x) - static_cast<float>(origin.x) + model->at(0, 3)' }) },

    @{ Name = "pocatek: sada se kresli od pocatku sveta"; File = "GLibpp\src\Engine\Render\DrawListSubmit.h"; Edits = @(
        @{ Old = 'return relocated ? WorldPosition(p).relativeTo(origin) : p;'
           New = 'return p;' }) },

    @{ Name = "pocatek: bunky sady se neposunou"; File = "GLibpp\src\Engine\Render\DrawListSubmit.h"; Edits = @(
        @{ Old = '!cells.outsideWorld(placedBounds(set.cells[c]));'
           New = '!cells.outsideWorld(set.cells[c]);' }) },

    @{ Name = "pocatek: vrhajici objekt se vybira ve svete"; File = "GLibpp\src\Engine\Render\DrawListSubmit.h"; Edits = @(
        @{ Old = '!shadows->casts(placedPoint(item->center), item->radius)'
           New = '!shadows->casts(item->center, item->radius)' }) },

    @{ Name = "pocatek: stara pasma stinu se neposunou"; File = "GLibpp\src\Engine\Render\DrawListSubmit.h"; Edits = @(
        @{ Old = 'drawn.moveOrigin(now.getOrigin() - r.state.shadowOriginBefore);'
           New = '(void)drawn;' }) },

    @{ Name = "pocatek: pasma stinu se posunou opacne"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 'c.x -= dot(c.axes.right, by);'
           New = 'c.x += dot(c.axes.right, by);' }) },

    @{ Name = "pocatek: vertex shader dostane posunuty pohled"; File = "GLibpp\src\Engine\Render\DrawingState.h"; Edits = @(
        @{ Old = 'relocates ? worldView() : view, projection'
           New = 'view, projection' }) },

    @{ Name = "pocatek: mesh se vystredi necelym cislem"; File = "GLibpp\src\Engine\Geometry\MeshData.h"; Edits = @(
        @{ Old = 'v.x -= center.x;'
           New = 'v.x -= center.x + 0.01f;' }) },

    @{ Name = "demo: paprsek ICR se v zatacce nekresli"; File = $demoGame; Edits = @(
        @{ Old = '        {
            out.drawMesh(*icr, objects.icrBeam);
        }'
           New = '            ;' }) },

    @{ Name = "typ hry: stav nemusi mit interpolaci"; File = $source; Edits = @(
        @{ Old = '
        && (HasSlerp<typename Game::State> || HasLerp<typename Game::State>)'
           New = '' }) },

    @{ Name = "typ hry: stavba draw listu nemusi byt const"; File = $source; Edits = @(
        @{ Old = '&& requires(const Game& game,
                    DrawList& out,'
           New = '&& requires(Game& game,
                    DrawList& out,' }) },

    @{ Name = "demo: stojici objekty se nekresli"; File = $demoGame; Edits = @(
        @{ Old = 'out.drawStatic(objects.staticObjects);'
           New = '' }) },

    @{ Name = "demo: kostel v zapecene sade chybi"; File = $demoGame; Edits = @(
        @{ Old = 'place(object.model, object.transform, object.color.value_or(Color::White()));'
           New = '(void)object;' }) },

    @{ Name = "demo: kapacita draw listu podhodnoti snimek"; File = $demoGame; Edits = @(
        @{ Old = 'static constexpr size_t kDrawListCommands = 128;'
           New = 'static constexpr size_t kDrawListCommands = 8;' }) },

    @{ Name = "kamera: projekce ma pevny pomer stran"; File = $drawCommand; Edits = @(
        @{ Old = 'camera.projection(viewport.computeAspectRatio())'
           New = 'camera.projection(4.0f / 3.0f)' }) },

    @{ Name = "snimek: nezacina s viewportem okna"; File = $framePipeline; Edits = @(
        @{ Old = 'drawingState.setViewport(target.viewport);'
           New = '' }) },

    @{ Name = "snimek: nezacina s hloubkou okna"; File = $framePipeline; Edits = @(
        @{ Old = 'drawingState.depthbufferHandle = target.depthbuffer;'
           New = 'drawingState.depthbufferHandle = TARGET_INVALID;' }) },

    @{ Name = "demo: pozadi ignoruje nastaveni"; File = $demoGame; Edits = @(
        @{ Old = 'out.clear(Color::Grayscale(clearGray));'
           New = 'out.clear(Color::Grayscale(0.4f));' }) },

    @{ Name = "demo: panel s obrazkem pouziva shader capture panelu"; File = $demoGame; Edits = @(
        @{ Old = '.shader = panelShader,
            .texture = panelTexture,'
           New = '.shader = capturePanelShader,
            .texture = panelTexture,' }) },

    @{ Name = "demo: zrcadlo ukazuje texturu hloubky"; File = $demoGame; Edits = @(
        @{ Old = '.texture = objects.fbTexture,'
           New = '.texture = objects.depthTexture,' }) },

    @{ Name = "demo: barva se zachytava do textury hloubky"; File = $demoGame; Edits = @(
        @{ Old = 'out.copyColor(objects.fbTexture);'
           New = 'out.copyColor(objects.depthTexture);' }) },

    @{ Name = "demo: zachyceni pred kreslenim os"; File = $demoGame; Edits = @(
        @{ Old = 'out.copyColor(objects.fbTexture);'
           New = '' },
        @{ Old = 'out.drawAxis(wheelBR * wheelScale);'
           New = 'out.copyColor(objects.fbTexture); out.drawAxis(wheelBR * wheelScale);' }) },

    @{ Name = "orientace: koule rubem ven"; File = $meshFactory; Edits = @(
        @{ Old = 'addTriangle(msh, i0, i1, i2);   // prvni'
           New = 'addTriangle(msh, i0, i2, i1);   // prvni' }) },

    @{ Name = "orientace: druhy trojuhelnik pasu koule rubem ven"; File = $meshFactory; Edits = @(
        @{ Old = 'addTriangle(msh, i1, i3, i2);   // druhy'
           New = 'addTriangle(msh, i1, i2, i3);   // druhy' }) },

    @{ Name = "orientace: dolni podstava valce rubem ven"; File = $meshFactory; Edits = @(
        @{ Old = 'addTriangle(msh, bottomCenter, bottomVertex(i), bottomVertex(i + 1));'
           New = 'addTriangle(msh, bottomCenter, bottomVertex(i + 1), bottomVertex(i));' }) },

    @{ Name = "orientace: teren rubem k +Z"; File = $meshFactory; Edits = @(
        @{ Old = 'uint32_t i1 = i0 + 1;
            uint32_t i2 = i0 + size;'
           New = 'uint32_t i2 = i0 + 1;
            uint32_t i1 = i0 + size;' }) },

    @{ Name = "orientace: plast valce rubem ven"; File = $meshFactory; Edits = @(
        @{ Old = 'addTriangle(msh, topVertex(i), topVertex(i + 1), bottomVertex(i));'
           New = 'addTriangle(msh, topVertex(i), bottomVertex(i), topVertex(i + 1));' }) },

    @{ Name = "orientace: horni podstava valce rubem ven"; File = $meshFactory; Edits = @(
        @{ Old = 'addTriangle(msh, topCenter, topVertex(i + 1), topVertex(i));'
           New = 'addTriangle(msh, topCenter, topVertex(i), topVertex(i + 1));' }) },

    @{ Name = "orientace: jeden trojuhelnik krychle rubem ven"; File = $meshFactory; Edits = @(
        @{ Old = '0,2,1,  2,0,3,'
           New = '0,1,2,  2,0,3,' }) },

    @{ Name = "orientace: jeden trojuhelnik icosanu rubem ven"; File = $meshFactory; Edits = @(
        @{ Old = '0,11,5,  0,5,1,'
           New = '0,5,11,  0,5,1,' }) },

    @{ Name = "orientace: quad rubem k +Z"; File = $meshFactory; Edits = @(
        @{ Old = '0, 1, 2,
        2, 3, 0'
           New = '0, 2, 1,
        2, 0, 3' }) },

    @{ Name = "docasny mesh: posun ho zkopiruje"; File = $mesh; Edits = @(
        @{ Old = 'applyTransformation(mtx);   // *this ma jmeno, vola se varianta vyse
        return std::move(*this);'
           New = 'applyTransformation(mtx);
        return *this;' }) },
    @{ Name = "docasny mesh: prohozeni stran ho zkopiruje"; File = $mesh; Edits = @(
        @{ Old = '        flipFaces();
        return std::move(*this);'
           New = '        flipFaces();
        return *this;' }) },
    @{ Name = "orientace: flipFaces nic neprohodi"; File = $mesh; Edits = @(
        @{ Old = 'std::swap(indices[i + 1], indices[i + 2]);'
           New = 'std::swap(indices[i + 1], indices[i + 1]);' }) },

    # puvodni chyba doslova: smer, kterym svetlo leti, misto smeru ke svetlu
    @{ Name = "Lambert: sviti se na odvracene plochy"; File = $lambert; Edits = @(
        @{ Old = 'const LightColor I = lightOn(uni, tri.nx * uni.lightX + tri.ny * uni.lightY + tri.nz * uni.lightZ);'
           New = 'const LightColor I = lightOn(uni, -(tri.nx * uni.lightX + tri.ny * uni.lightY + tri.nz * uni.lightZ));' }) },

    # ---- backend DIB: cela cesta mesh -> pixely (test_backend.cpp) ----

    # ---- alfa test, barvy vrcholu a michani na karte (Funkce-32 az Funkce-34) ----
    @{ Name = "material opengl: alfa test se nezepta"; File = $glslMeshFragment; Edits = @(
        @{ Old = '        else if (float(nearestTexel().a) < u[4].z)
        {
            discard;   // AlphaTested.h
        }'
           New = '           // AlphaTested.h' }) },

    @{ Name = "material opengl: po michani zustane zapis hloubky vypnuty"; File = $geometryGl; Edits = @(
        @{ Old = 'api.DepthMask(1);'
           New = '' }) },

    @{ Name = "material opengl: michani zapise hloubku"; File = $geometryGl; Edits = @(
        @{ Old = 'api.DepthMask(0);'
           New = '' }) },

    @{ Name = "material opengl: michani bez rovnosti hloubky"; File = $geometryGl; Edits = @(
        @{ Old = 'api.DepthFunc(gl::kLessOrEqual);'
           New = '' }) },

    @{ Name = "material opengl: barva vrcholu se nepouzije"; File = $glslMeshFragment; Edits = @(
        @{ Old = ': tinted(ivec4(lit, texel.a)), gleam);'
           New = ': ivec4(lit, texel.a), gleam);' }) },

    @{ Name = "material d3d12: alfa test se nezepta"; File = $hlslMeshPixel; Edits = @(
        @{ Old = '        else if (float(nearestTexel(v.uv).a) < u[4].z)
        {
            discard;   // AlphaTested.h
        }'
           New = '           // AlphaTested.h' }) },

    @{ Name = "material d3d12: michani zapise hloubku"; File = $geometryD3D12; Edits = @(
        @{ Old = 'mode.blend ? D3D12_DEPTH_WRITE_MASK_ZERO : D3D12_DEPTH_WRITE_MASK_ALL'
           New = 'D3D12_DEPTH_WRITE_MASK_ALL' }) },

    @{ Name = "material d3d12: michani bez rovnosti hloubky"; File = $geometryD3D12; Edits = @(
        @{ Old = 'mode.blend ? D3D12_COMPARISON_FUNC_LESS_EQUAL : D3D12_COMPARISON_FUNC_LESS'
           New = 'D3D12_COMPARISON_FUNC_LESS' }) },

    @{ Name = "material d3d12: michani bez hloubky se nemicha"; File = $geometryD3D12; Edits = @(
        @{ Old = '(depth ? pipelines->blended : pipelines->blendedNoDepth)['
           New = '(depth ? pipelines->blended : pipelines->filledNoDepth)[' }) },

    @{ Name = "material karta: alfa test se do konstant nedostane"; File = $drawConstants; Edits = @(
        @{ Old = 'drawingState.alphaTest && !drawingState.blend && !wired;'
           New = 'false;' }) },

    @{ Name = "material karta: alfa test i pri michani"; File = $drawConstants; Edits = @(
        @{ Old = 'drawingState.alphaTest && !drawingState.blend && !wired;'
           New = 'drawingState.alphaTest && !wired;' }) },

    @{ Name = "material opengl: michani zustane zapnute"; File = $geometryGl; Edits = @(
        @{ Old = 'api.Disable(gl::kBlend);
                api.DepthFunc(gl::kLess);'
           New = 'api.DepthFunc(gl::kLess);' }) },

    @{ Name = "material opengl: po michani plati dal rovnost hloubky"; File = $geometryGl; Edits = @(
        @{ Old = 'api.DepthFunc(gl::kLess);
                api.DepthMask(1);'
           New = 'api.DepthMask(1);' }) },

    @{ Name = "sada: pruhledna polozka se kresli mezi ostatnimi"; File = $staticSet; Edits = @(
        @{ Old = 'if (isBlended(material))'
           New = 'if (false && isBlended(material))' }) },

    @{ Name = "sada: pruhledne polozky v opacnem poradi"; File = $staticSet; Edits = @(
        @{ Old = 'set.blended.push_back(BlendedItem{'
           New = 'set.blended.insert(set.blended.begin(), BlendedItem{' }) },

    # ---- alfa test (Material::alphaTest, AlphaTested.h; Funkce-32) ----
    @{ Name = "alfa test: prehrani neprenese priznak z materialu"; File = $submit; Edits = @(
        @{ Old = '                drawingState.alphaTest = material.alphaTest;'
           New = '' }) },

    # ---- vyhlazovani hran (Funkce-40) ----
    @{ Name = "vyhlazovani: d3d12 alfa test bez vzorku"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'coverage = alphaCoverage(v);'
           New = 'coverage = nearestTexel(v.uv).a < 128 ? 0u : ~0u;' }) },
    @{ Name = "vyhlazovani: opengl alfa test bez vzorku"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'gl_SampleMask[0] = alphaCoverage();'
           New = 'gl_SampleMask[0] = nearestTexel().a < 128 ? 0 : ~0;' }) },
    @{ Name = "vyhlazovani: d3d12 hotovy obraz se neslouci"; File = $backendD3D12; Edits = @(
        @{ Old = 'color->resolveTo(*list, *color->resolved.Get());'
           New = '(void)list;' }) },
    @{ Name = "vyhlazovani: opengl hotovy obraz se neslouci"; File = $backendGl; Edits = @(
        @{ Old = '            if (color->isMultisampled())
            {
                color->resolveTo(color->resolvedFramebuffer);
            }'
           New = '' }) },
    @{ Name = "vyhlazovani: d3d12 hloubka s jinym poctem vzorku"; File = $backendD3D12; Edits = @(
        @{ Old = 'descriptor.samples = descriptor.usage == TextureUsage::ShaderResource ? 1 :'
           New = 'descriptor.samples = descriptor.usage != TextureUsage::ColorAttachment ? 1 :' }) },
    @{ Name = "vyhlazovani: opengl textura dostane vic vzorku"; File = $backendGl; Edits = @(
        @{ Old = 'descriptor.samples = descriptor.usage == TextureUsage::ShaderResource ? 1 :'
           New = 'descriptor.samples =' }) },
    @{ Name = "snimek: hloubka obracene"; File = "GLibpp\src\Engine\Render\DepthRange.h"; Edits = @(
        @{ Old = 'std::clamp(1.0f - far01, 0.0f, 1.0f)'
           New = 'std::clamp(far01, 0.0f, 1.0f)' }) },
    @{ Name = "snimek: hloubka linearne misto logaritmicky"; File = "GLibpp\src\Engine\Render\DepthRange.h"; Edits = @(
        @{ Old = 'range.valid() ? std::log(range.distance(d) / range.nearZ) * scale : d'
           New = 'd' }) },
    @{ Name = "snimek: plati projekce posledniho kresleni"; File = "GLibpp\src\Engine\Render\Screenshot.h"; Edits = @(
        @{ Old = 'bound = c->target.target == depthbuffer;'
           New = 'bound = false;' }) },
    @{ Name = "snimek: zrcatko se bere za okno"; File = "GLibpp\src\Engine\Render\Screenshot.h"; Edits = @(
        @{ Old = 'bound = c->target.target == depthbuffer;'
           New = 'bound = true;' }) },
    @{ Name = "snimek: prazdno v mape stinu neni cerne"; File = "GLibpp\src\Engine\Render\Screenshot.h"; Edits = @(
        @{ Old = ': uint16_t(0));'
           New = ': uint16_t(6000));' }) },
    @{ Name = "snimek: druhy snimek v teze sekunde prepise prvni"; File = "GLibpp\src\Engine\Host\ScreenshotSaver.h"; Edits = @(
        @{ Old = 'return std::filesystem::exists(base / (name + "_barva.png"))
                || std::filesystem::exists(base / (name + "_hloubka.png"));'
           New = 'return false;' }) },
    @{ Name = "snimek: slozka se nehleda podle work"; File = "GLibpp\src\Engine\Host\ScreenshotSaver.h"; Edits = @(
        @{ Old = 'std::filesystem::is_directory(place / *folder.begin(), ignored)'
           New = 'false' }) },
    @{ Name = "snimek: drzena F9 uklada porad"; File = $hostPlatform; Edits = @(
        @{ Old = 'justPressed(screenshotKeyDown, pressed)'
           New = 'pressed' }) },
    @{ Name = "snimek: zapis s beznou prioritou"; File = "GLibpp\src\Engine\Host\ScreenshotSaver.h"; Edits = @(
        @{ Old = 'OS::setThreadPriority(ThreadPriority::BelowNormal);'
           New = '' }) },
    @{ Name = "snimek: DIB vraci NDC"; File = $backendDib; Edits = @(
        @{ Old = 'out.depth.push_back(z * 0.5f + 0.5f);'
           New = 'out.depth.push_back(z);' }) },
    @{ Name = "snimek: opengl vic vzorku bez slouceni hloubky"; File = $targetGl; Edits = @(
        @{ Old = 'isDepth() ? gl::kDepthBufferBit : gl::kColorBufferBit'
           New = 'gl::kColorBufferBit' }) },
    @{ Name = "snimek: d3d12 prohozene bity hloubky"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\DepthBits.ps.hlsl"; Edits = @(
        @{ Old = 'float4((bits >> 16) & 255, (bits >> 8) & 255'
           New = 'float4((bits >> 8) & 255, (bits >> 16) & 255' }) },
    @{ Name = "snimek: mapa stinu se nehlasi jako nakreslena"; File = $submit; Edits = @(
        @{ Old = 'r.state.shadowMapDrawn = true;'
           New = '' }) },
    @{ Name = "snimek: PNG ma prohozenou cervenou a modrou"; File = "GLibpp\src\Platform\Win32\Image\ImageSaverWin32.h"; Edits = @(
        @{ Old = 'row[x * 3 + 0] = uint8_t(pixel);'
           New = 'row[x * 3 + 0] = uint8_t(pixel >> 16);' }) },
    @{ Name = "snimek: smycka nezada rozsah hloubky"; File = $renderer; Edits = @(
        @{ Old = 'pipeline.step(timer.sinceStart(), shoot, '
           New = 'pipeline.step(timer.sinceStart(), false, ' }) },
    @{ Name = "snimek: mapa stinu z drivejsiho snimku"; File = "GLibpp\src\Engine\Render\FramePipeline.h"; Edits = @(
        @{ Old = 'submitState.shadowMapDrawn = false;'
           New = '' }) },
    @{ Name = "snimek: po ztrate fokusu zustane F9 drzena"; File = $hostPlatform; Edits = @(
        @{ Old = 'screenshotKeyDown = false;
            splitViewKeyDown'
           New = 'splitViewKeyDown' }) },
    @{ Name = "snimek: druhy snimek ceka na zapis prvniho"; File = "GLibpp\src\Engine\Host\ScreenshotSaver.h"; Edits = @(
        @{ Old = 'if (busy.load(std::memory_order_acquire))'
           New = 'if (false)' }) },
    @{ Name = "pohled: panely nepokryji cely sloupec"; File = "GLibpp\src\Engine\Render\SplitView.h"; Edits = @(
        @{ Old = 'height - top - below };'
           New = 'height - top - below - 1 };' }) },
    @{ Name = "pohled: obrazek hloubky zkresleny"; File = "GLibpp\src\Engine\Render\SplitView.h"; Edits = @(
        @{ Old = 'height / 2 - kGap, v.main.width, v.main.height)'
           New = 'height / 2 - kGap, 1, 1)' }) },
    @{ Name = "pohled: hra dostane cele okno"; File = "GLibpp\src\Engine\Render\FramePipeline.h"; Edits = @(
        @{ Old = 'target.viewport = split.main;'
           New = '' }) },
    @{ Name = "pohled: stary panel stinu bez mapy"; File = "GLibpp\src\Engine\Render\FramePipeline.h"; Edits = @(
        @{ Old = 'panel.shadowMap = false;
            panel.image = panel.source = {};'
           New = 'panel.shadowMap = false;' }) },
    @{ Name = "pohled: panel bez rozsahu hloubky"; File = "GLibpp\src\Engine\Render\FramePipeline.h"; Edits = @(
        @{ Old = 'split.depth.range = depthRange;'
           New = '' }) },
    @{ Name = "pohled: drzena F8 porad prepina"; File = $hostPlatform; Edits = @(
        @{ Old = 'justPressed(splitViewKeyDown, pressed)'
           New = 'pressed' }) },
    @{ Name = "cela obrazovka: drzena F11 porad prepina"; File = $hostPlatform; Edits = @(
        @{ Old = 'justPressed(fullscreenKeyDown, pressed)'
           New = 'pressed' }) },
    @{ Name = "cela obrazovka: po ztrate fokusu zustane F11 drzena"; File = $hostPlatform; Edits = @(
        @{ Old = '            fullscreenKeyDown = false;'
           New = '' }) },
    @{ Name = "cela obrazovka: F11 jen zapina"; File = "GLibpp\src\Engine\Host\Host.h"; Edits = @(
        @{ Old = 'platform.setFullscreen(!platform.isFullscreen());'
           New = 'platform.setFullscreen(true);' }) },
    @{ Name = "cela obrazovka: konzole nezna stav okna"; File = "GLibpp\src\Engine\Host\Host.h"; Edits = @(
        @{ Old = 'return platform.isFullscreen(); };'
           New = 'return false; };' }) },
    @{ Name = "cela obrazovka: neplatna hodnota prikazu okno zmeni"; File = "GLibpp\src\Engine\Host\GameConsole.h"; Edits = @(
        @{ Old = 'if (valid)
                    {
                        write(on);'
           New = 'if (true)
                    {
                        write(on);' }) },
    @{ Name = "cela obrazovka: prepinac --fullscreen nic nedela"; File = "GLibpp\src\Engine\Host\HostOptions.h"; Edits = @(
        @{ Old = 'settings.fullscreen = true;'
           New = '' }) },
    @{ Name = "ztracena karta: smycka kresli dal"; File = "GLibpp\src\Engine\Render\Renderer.h"; Edits = @(
        @{ Old = 'control.deviceLost = true;
                    break;'
           New = '' }) },
    @{ Name = "ztracena karta: hostitel si ji nevsimne"; File = "GLibpp\src\Engine\Host\Host.h"; Edits = @(
        @{ Old = 'else if (rendering->deviceLost() && running.isRunning())'
           New = 'else if (false)' }) },
    @{ Name = "ztracena karta: zkousi se jen jednou"; File = "GLibpp\src\Engine\Host\Host.h"; Edits = @(
        @{ Old = 'if (attempt == DeviceRecovery::kAttempts)'
           New = 'if (true)' }) },
    @{ Name = "ztracena karta: zavreni okna obnovu nezastavi"; File = "GLibpp\src\Engine\Host\Host.h"; Edits = @(
        @{ Old = 'for (uint32_t attempt = 1; running.isRunning(); ++attempt)'
           New = 'for (uint32_t attempt = 1; ; ++attempt)' }) },
    @{ Name = "ztracena karta: obnovuje se donekonecna"; File = "GLibpp\src\Engine\Host\DeviceRecovery.h"; Edits = @(
        @{ Old = 'return losses.size() < kMostLosses;'
           New = 'return true;' }) },
    @{ Name = "ztracena karta: pocitaji se i davne ztraty"; File = "GLibpp\src\Engine\Host\DeviceRecovery.h"; Edits = @(
        @{ Old = 'losses.pop_front();'
           New = 'break;' }) },
    @{ Name = "ztracena karta: d3d12 ji nepozna"; File = "GLibpp\src\Engine\Render\Backend\D3D12\BackendD3D12.h"; Edits = @(
        @{ Old = 'lost = FAILED(removed);'
           New = '' }) },
    @{ Name = "pohled: DIB kresli pres celou plochu"; File = $backendDib; Edits = @(
        @{ Old = 'x - image.x < image.width && y - image.y < image.height'
           New = 'true' }) },
    @{ Name = "pohled: opengl bez orezu na panel"; File = $geometryGl; Edits = @(
        @{ Old = 'api.Scissor(int32_t(panel.area.x), int32_t(panel.area.y), int32_t(panel.area.width), int32_t(panel.area.height));'
           New = 'api.Scissor(0, 0, int32_t(color.descriptor.width), int32_t(color.descriptor.height));' }) },
    @{ Name = "pohled: opengl rozsah jednoho pasma pro vsechna"; File = "GLibpp\src\Engine\Render\Backend\OpenGL\Shaders\ShadowPanel.vert"; Edits = @(
        @{ Old = 'ivec2(i % 2, i / 2) * size +'
           New = '' }) },
    @{ Name = "pohled: d3d12 rozsah jednoho pasma pro vsechna"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\ShadowPanel.vs.hlsl"; Edits = @(
        @{ Old = 'int2(i % 2, i / 2) * size +'
           New = '' }) },
    @{ Name = "pohled: d3d12 prazdno v mape neni cerne"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\ShadowPanel.ps.hlsl"; Edits = @(
        @{ Old = 'return 0.0;'
           New = 'return 1.0;' }) },
    @{ Name = "pohled: opengl linearni stupnice"; File = "GLibpp\src\Engine\Render\Backend\OpenGL\Shaders\DepthPanel.frag"; Edits = @(
        @{ Old = 'u[2].z > 0.0 ? log(u[2].y / (u[2].y - d * (u[2].y - u[2].x))) * u[2].z : d'
           New = 'd' }) },
    @{ Name = "pohled: opengl nuzky zustanou zapnute"; File = $geometryGl; Edits = @(
        @{ Old = 'int32_t(panel.area.height));
            api.DrawArrays(gl::kTriangles, 0, 3);
            api.Disable(gl::kScissorTest);'
           New = 'int32_t(panel.area.height));
            api.DrawArrays(gl::kTriangles, 0, 3);' }) },
    @{ Name = "pohled: d3d12 hloubka zustane ve stavu pro cteni"; File = $backendD3D12; Edits = @(
        @{ Old = 'transitionD3D12(*list, *d->texture.Get(), kForShaders, d->drawState());'
           New = '' }) },
    @{ Name = "pohled: po ztrate fokusu zustane F8 drzena"; File = $hostPlatform; Edits = @(
        @{ Old = 'splitViewKeyDown = false;
            fullscreenKeyDown'
           New = 'fullscreenKeyDown' }) },
    @{ Name = "pohled: d3d12 linearni stupnice"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\DepthPanel.hlsli"; Edits = @(
        @{ Old = 'u[2].z > 0.0 ? log(u[2].y / (u[2].y - d * (u[2].y - u[2].x))) * u[2].z : d'
           New = 'd' }) },
    @{ Name = "pohled: deli se i maly obraz"; File = "GLibpp\src\Engine\Render\SplitView.h"; Edits = @(
        @{ Old = 'width >= kSmallest && height >= kSmallest'
           New = 'true' }) },
    @{ Name = "pohled: cte se i mimo hloubku"; File = "GLibpp\src\Engine\Render\Backend\Common\GuardedBackend.h"; Edits = @(
        @{ Old = 'uint64_t(source.x) + source.width > from.width'
           New = 'false' }) },
    @{ Name = "stiny: vzdalena pasma bez rezervy"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 'const float slack = s.mayStay(i) ? kFarSlack : 0.0f;'
           New = 'const float slack = 0.0f;' }) },
    @{ Name = "stiny: stare pasmo se nepoznava podle zaberu"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 'if (!mayStay(i) || due(i, frame) || !covers(drawn.cascades[i], cascades[i]))'
           New = 'if (!mayStay(i) || due(i, frame))' }) },
    @{ Name = "stiny: pasmo se casem neobnovi"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 'if (!mayStay(i) || due(i, frame) ||'
           New = 'if (!mayStay(i) ||' }) },
    @{ Name = "stiny: vsechna vzdalena pasma v jednom snimku"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 'return frame % period == period / 2;'
           New = 'return frame % period == 0;' }) },
    @{ Name = "stiny: nejblizsi pasmo se necha taky"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 'return i == 0 ? 1u : std::max('
           New = 'return std::max(' }) },
    @{ Name = "stiny: farInterval 1 pasma necha"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 'return interval(i) == 1;'
           New = 'return i == 0;' }) },
    @{ Name = "stiny: otocene svetlo stare pasmo necha"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 'drawn.radius != wanted.radius || !(dot(from.toward, to.toward) >= kMaxTurnCos)'
           New = 'drawn.radius != wanted.radius' }) },
    @{ Name = "stiny: jine nastaveni pasma necha"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = '                || !(drawn.settings == settings))'
           New = '                )' }) },
    @{ Name = "stiny: jina sada pasma necha"; File = $submit; Edits = @(
        @{ Old = 'r.state.shadowSetBefore == set ? r.state.shadowsBefore : ShadowMap{}'
           New = 'r.state.shadowsBefore' }) },
    @{ Name = "stiny: ponechane pasmo se kresli do nesmazane mapy"; File = $submit; Edits = @(
        @{ Old = 'r.backend.shadowMapClear(map, shadows.tile(i));'
           New = '' }) },
    @{ Name = "stiny: pasma se porad smazou vsechna"; File = $submit; Edits = @(
        @{ Old = 'r.backend.shadowMapBegin(map, whole);'
           New = 'r.backend.shadowMapBegin(map, true);' }) },
    @{ Name = "stiny: opengl smaze misto pasma celou mapu"; File = $backendGl; Edits = @(
        @{ Old = 'int32_t(area.x), int32_t(area.y), 0,
                                     int32_t(area.width), int32_t(area.height), 1,'
           New = '0, 0, 0,
                                     int32_t(map->descriptor.width), int32_t(map->descriptor.height), 1,' }) },
    @{ Name = "stiny: d3d12 smaze misto pasma celou mapu"; File = $backendD3D12; Edits = @(
        @{ Old = 'Target::kDepthFar, 0, 1, &part);'
           New = 'Target::kDepthFar, 0, 0, nullptr);' }) },
    @{ Name = "stiny: vsechna vzdalena pasma po stejnem poctu snimku"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = ' >> (count - 1 - i), 1u)'
           New = ', 1u)' }) },
    @{ Name = "stiny: posun podel svetla se nepozna"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = '
                && std::fabs(dot(from.toward, middle) - drawn.z) <= allowed;'
           New = ';' }) },
    @{ Name = "stiny: konstanty s osami prvniho pasma"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 'const Vec4* const axes[] = { &c.axes.right, &c.axes.up, &c.axes.toward };'
           New = 'const Vec4* const axes[] = { &cascades[0].axes.right, &cascades[0].axes.up, &cascades[0].axes.toward };' }) },
    @{ Name = "stiny: opengl misto pasma nesmaze"; File = $backendGl; Edits = @(
        @{ Old = 'int32_t(area.width), int32_t(area.height), 1,'
           New = '0, 0, 1,' }) },
    @{ Name = "stiny: d3d12 misto pasma nesmaze"; File = $backendD3D12; Edits = @(
        @{ Old = 'list->ClearDepthStencilView(map->view, D3D12_CLEAR_FLAG_DEPTH, Target::kDepthFar, 0, 1, &part);'
           New = '(void)part;' }) },
    @{ Name = "stiny: kotva v pocatku sveta"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 'std::round(eye.x / radius) * radius'
           New = '0.0f' }) },
    @{ Name = "stiny: stred pasma se nezaokrouhli"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 'std::floor(dot(axes.right, d) / step + 0.5f) * step'
           New = 'dot(axes.right, d)' }) },
    @{ Name = "stiny: pasmo bez rezervy na okraj"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = '(r + s.softReach()) / (1.0f - 2.0f * spare / float(s.tileSize))'
           New = 'r' }) },
    @{ Name = "stiny: hloubka obracene"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 'm.at(2, 2) = -1.0f / depthHalf;
            m.at(2, 3) = c.z / depthHalf;'
           New = 'm.at(2, 2) = 1.0f / depthHalf;
            m.at(2, 3) = -c.z / depthHalf;' }) },
    @{ Name = "stiny: opengl mapa se nemaze"; File = $backendGl; Edits = @(
        @{ Old = '            if (const Target* map = shadowMap(h); map && clear)
            {
                api.ClearNamedFramebufferfv(map->framebuffer, gl::kDepth, 0, &kDepthFar);
            }'
           New = '' }) },
    @{ Name = "stiny: d3d12 mapa se nemaze"; File = $backendD3D12; Edits = @(
        @{ Old = 'list->ClearDepthStencilView(map->view, D3D12_CLEAR_FLAG_DEPTH, Target::kDepthFar, 0, 0, nullptr);
            }
        }

        void shadowMapClear'
           New = '}
        }

        void shadowMapClear' }) },
    @{ Name = "stiny: cerne svetlo je vrha"; File = $submit; Edits = @(
        @{ Old = 'if (map == TARGET_INVALID || !(now.lightDiffuse.r > 0.0f || now.lightDiffuse.g > 0.0f || now.lightDiffuse.b > 0.0f))'
           New = 'if (map == TARGET_INVALID)' }) },
    @{ Name = "stiny: neznama sada necha drivejsi"; File = $submit; Edits = @(
        @{ Old = 'now.shadows = {};   // plati jen posledni command, i kdyz nic nenakresli'
           New = '' }) },
    @{ Name = "stiny: vrha jen to, co saha stredem do pasma"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 'const float reach = c.radius + r;'
           New = 'const float reach = c.radius;' }) },
    @{ Name = "stiny: vrstva mapy nepojme rohy zaberu"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 's.depthHalf = 2.0f * largestRadius + settings.casterReach;'
           New = 's.depthHalf = largestRadius;' }) },
    @{ Name = "stiny: drobnosti vrhaji vsude"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 'return r * float(tileSize) >= settings.minCasterTexels * cascades[i].radius;'
           New = 'return true;' }) },
    @{ Name = "stiny: casterDetail urovne detailu nemeni"; File = $submit; Edits = @(
        @{ Old = 'const float farther = 1.0f / (detail * detail);'
           New = 'const float farther = 1.0f;' }) },
    @{ Name = "stiny: casterDetail zapomene na bunky"; File = $submit; Edits = @(
        @{ Old = 'reach[c] = { nearest * nearest * farther, farthest * farthest * farther };'
           New = 'reach[c] = { nearest * nearest, farthest * farthest };' }) },
    @{ Name = "stiny: casterDetail dosah materialu nemeni"; File = $submit; Edits = @(
        @{ Old = 'const float reach = (distance + std::sqrt((hx * hx + hy * hy + hz * hz) * scale)) * detail;'
           New = 'const float reach = distance + std::sqrt((hx * hx + hy * hy + hz * hz) * scale);' }) },
    @{ Name = "stiny: casterDetail meni i obraz"; File = $submit; Edits = @(
        @{ Old = 'const float detail = shadows ? shadows->detail() : 1.0f;'
           New = 'const float detail = shadows ? shadows->detail() : drawingState.shadows.settings.casterDetail;' }) },
    @{ Name = "stiny: casterDetail hrubsi i u bodovych svetel"; File = "GLibpp\src\Engine\Render\PointLight.h"; Edits = @(
        @{ Old = 'return 1.0f;'
           New = 'return 0.5f;' }) },
    @{ Name = "stiny: casterDetail instance se nepouzije"; File = $submit; Edits = @(
        @{ Old = 'if (outOfRange(model, shadows ? item->casterRange : item->range)'
           New = 'if (outOfRange(model, item->range)' }) },
    @{ Name = "stiny: casterDetail instance neplati pro cast"; File = $submit; Edits = @(
        @{ Old = 'const Assets::StaticSet::Range& range = shadows ? part.casterRange : part.range;'
           New = 'const Assets::StaticSet::Range& range = part.range;' }) },
    @{ Name = "stiny: casterDetail instance bez kontroly"; File = "GLibpp\src\Engine\Assets\StaticSet.h"; Edits = @(
        @{ Old = 'if (detail > 0.0f && detail <= 1.0f)'
           New = '' }) },
    @{ Name = "stiny: neplatny casterDetail projde"; File = "GLibpp\src\Engine\Render\ShadowSettings.h"; Edits = @(
        @{ Old = '&& casterDetail >= kMinCasterDetail && casterDetail <= 1.0f'
           New = '' }) },
    @{ Name = "stiny: setLight stiny necha"; File = $submit; Edits = @(
        @{ Old = 'r.drawingState.shadows = {};   // patrily predchozimu svetlu'
           New = '' }) },
    @{ Name = "stiny: stav kresleni se nevrati"; File = $submit; Edits = @(
        @{ Old = 'now = before;'
           New = 'now.shadowPass = false;' }) },
    @{ Name = "stiny: vzdalenost od svetla misto od kamery"; File = $submit; Edits = @(
        @{ Old = 'r.submitStaticSet(r.resources.staticSetGet(set), view, &casters);'
           New = 'r.submitStaticSet(r.resources.staticSetGet(set), shadows.lightView(i), &casters);' }) },
    @{ Name = "stiny: pruhledne vrhaji"; File = $submit; Edits = @(
        @{ Old = '                if (shadows)
                {
                    return;   // pruhledne stin nevrhaji
                }'
           New = '' }) },
    @{ Name = "stiny: hybajici se vrhaji"; File = $submit; Edits = @(
        @{ Old = '(material.wireframe || !material.vertexShader->castsShadow || !(material.shadowOpacity > 0.0f))'
           New = 'material.wireframe' }) },
    @{ Name = "stiny: hybajici se vrhaji pohyblivy stin i do pasem, ktera zustavaji"; File = $submit; Edits = @(
        @{ Old = 'if (!shadows->everyFrame() && !material.vertexShader->steady)'
           New = 'if (false)' }) },
    @{ Name = "stiny: hybajici se vrhaji stin jen v klidu"; File = $submit; Edits = @(
        @{ Old = 'if (!shadows->everyFrame() && !material.vertexShader->steady)'
           New = 'if (true)' }) },
    @{ Name = "stiny: kSteady se v pasmech necte"; File = $submit; Edits = @(
        @{ Old = '!shadows->everyFrame() && !material.vertexShader->steady'
           New = '!shadows->everyFrame()' }) },
    @{ Name = "stiny: kSteady vertex shaderu se necte"; File = "GLibpp\src\Engine\Assets\VertexProgram.h"; Edits = @(
        @{ Old = 'return S::kSteady;'
           New = 'return false;' }) },
    @{ Name = "stiny: kCastsShadow vertex shaderu se necte"; File = "GLibpp\src\Engine\Assets\VertexProgram.h"; Edits = @(
        @{ Old = 'return S::kCastsShadow;'
           New = 'return false;' }) },
    @{ Name = "stiny: hybajici se dostane v mape nulovou matici"; File = "GLibpp\src\Engine\Render\Backend\Common\DrawConstants.h"; Edits = @(
        @{ Old = 'if (drawingState.vertexShader->moves || drawingState.movesSurface())'
           New = 'if (false)' }) },
    @{ Name = "stiny: bodova svetla maji hybajici se v klidu"; File = "GLibpp\src\Engine\Render\PointLight.h"; Edits = @(
        @{ Old = 'bool everyFrame() const noexcept
        {
            return true;'
           New = 'bool everyFrame() const noexcept
        {
            return false;' }) },
    @{ Name = "stiny: draty vrhaji"; File = $submit; Edits = @(
        @{ Old = '(material.wireframe || !material.vertexShader->castsShadow || !(material.shadowOpacity > 0.0f))'
           New = '!material.vertexShader->castsShadow' }) },
    @{ Name = "stiny: d3d12 bez posunu od plochy"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'side * (1.5 * texel * u[28].z)'
           New = 'side * 0.0' }) },
    @{ Name = "stiny: opengl bez posunu od plochy"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'side * (1.5 * texel * u[28].z)'
           New = 'side * 0.0' }) },
    @{ Name = "stiny: d3d12 dosah se nehlida"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'if (fade >= 1.0)
    {
        return 1.0;
    }'
           New = 'fade = 0.0;' }) },
    @{ Name = "stiny: opengl dosah se nehlida"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'if (fade >= 1.0)
    {
        return 1.0;
    }'
           New = 'fade = 0.0;' }) },
    @{ Name = "stiny: d3d12 listi podle nejblizsiho texelu"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'image.Sample(filtered, v.uv).a < u[4].z / 320.0'
           New = 'nearestTexel(v.uv).a < 128' }) },
    @{ Name = "stiny: opengl listi podle nejblizsiho texelu"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'texture(image, vUv).a < u[4].z / 320.0'
           New = 'nearestTexel().a < 128' }) },
    @{ Name = "stiny: d3d12 bez alfa testu"; File = $geometryD3D12; Edits = @(
        @{ Old = 'drawingState.shadowOpacity < 1.0f || (drawingState.alphaTest && texture != ResourceViewsD3D12::kNone) ? pipelines->shadowTested : pipelines->shadow'
           New = 'pipelines->shadow' }) },
    @{ Name = "stiny: opengl nuzky zustanou"; File = $geometryGl; Edits = @(
        @{ Old = '            if (!color)
            {
                api.Disable(gl::kScissorTest);
            }'
           New = '' }) },
    @{ Name = "vyhlazovani: d3d12 pripoji hloubku s jinym poctem vzorku"; File = $backendD3D12; Edits = @(
        @{ Old = '&& t->descriptor.samples == color.descriptor.samples ? t'
           New = '? t' }) },
    @{ Name = "vyhlazovani: opengl pripoji hloubku s jinym poctem vzorku"; File = $backendGl; Edits = @(
        @{ Old = '&& d->descriptor.samples == color.descriptor.samples ? d'
           New = '? d' }) },
    @{ Name = "vyhlazovani: d3d12 vyda obraz s vic vzorky"; File = $targetD3D12; Edits = @(
        @{ Old = 'return resolved ? *resolved.Get() : *texture.Get();'
           New = 'return *texture.Get();' }) },
    @{ Name = "vyhlazovani: opengl veri pozadovanemu poctu vzorku"; File = $targetGl; Edits = @(
        @{ Old = '                if (samples > 1)
                {
                    descriptor.samples = uint32_t(samples);
                }'
           New = '' }) },
    @{ Name = "vyhlazovani: opengl zachyceni barvy bez slouceni"; File = $backendGl; Edits = @(
        @{ Old = '            if (from.isMultisampled())
            {
                from.resolveTo(to.framebuffer);
                return;
            }'
           New = '' }) },
    @{ Name = "svetla: druhe smaze stiny prvniho"; File = $submit; Edits = @(
        @{ Old = 'shadowMapBegin(map, slot == 0);'
           New = 'shadowMapBegin(map, true);' }) },
    @{ Name = "svetla: prvni necha mapu z minula"; File = $submit; Edits = @(
        @{ Old = 'shadowMapBegin(map, slot == 0);'
           New = 'shadowMapBegin(map, false);' }) },
    @{ Name = "svetla: mimo zaber se pocita"; File = $submit; Edits = @(
        @{ Old = 'if (!light.shines() || lightOutside(now, light, -1))'
           New = 'if (!light.shines())' }) },
    @{ Name = "svetla: neplatne se prida"; File = $submit; Edits = @(
        @{ Old = 'if (!light.shines() || lightOutside(now, light, -1))'
           New = 'if (lightOutside(now, light, -1))' }) },
    @{ Name = "svetla: pres limit stinu"; File = $submit; Edits = @(
        @{ Old = '&& now.pointLights.shadowed < r.state.pointShadowLights)'
           New = ')' }) },
    @{ Name = "svetla: nad limit se neohlasi"; File = $submit; Edits = @(
        @{ Old = 'if (r.state.pointLights > 0 && !std::exchange(r.state.tooManyLightsReported, true))'
           New = 'if (false)' }) },
    @{ Name = "svetla: stav kresleni se nevrati"; File = $submit; Edits = @(
        @{ Old = 'drawingState = before;'
           New = 'drawingState.shadowPass = false;' }) },
    @{ Name = "svetla: vsechny na prvnim miste"; File = $submit; Edits = @(
        @{ Old = 'pointLightSet(now.pointLights.count++,'
           New = 'pointLightSet((now.pointLights.count++, 0u),' }) },
    @{ Name = "svetla: do steny vrha i to za svetlem"; File = "GLibpp\src\Engine\Render\PointLight.h"; Edits = @(
        @{ Old = '(sign() * q[axis()] + 1.5f * radius)'
           New = '(std::fabs(q[axis()]) + 1.5f * radius)' }) },
    @{ Name = "svetla: vzdalene vrha"; File = "GLibpp\src\Engine\Render\PointLight.h"; Edits = @(
        @{ Old = '<= reach * reach
                &&'
           New = '>= 0.0f
                &&' }) },
    @{ Name = "svetla: zaporna stena miri kladne"; File = "GLibpp\src\Engine\Render\PointLight.h"; Edits = @(
        @{ Old = 'return face % 2 == 0 ? 1.0f : -1.0f;'
           New = 'return 1.0f;' }) },
    @{ Name = "svetla: steny bez okraje"; File = "GLibpp\src\Engine\Render\PointLight.h"; Edits = @(
        @{ Old = 'return 1.0f - 2.0f * kEdgeTexels / float(tileSize);'
           New = 'return 1.0f;' }) },
    @{ Name = "svetla: steny druheho pres prvni"; File = "GLibpp\src\Engine\Render\PointLight.h"; Edits = @(
        @{ Old = 'const uint32_t i = slot * PointShadowFace::kFaces + face;'
           New = 'const uint32_t i = face;' }) },
    @{ Name = "svetla: do sveta bez posunu"; File = "GLibpp\src\Engine\Render\PointLight.h"; Edits = @(
        @{ Old = 'rows[1 + r][3] = -(view'
           New = 'rows[1 + r][3] = 0.0f * (view' }) },
    @{ Name = "svetla: smycka pocet nepreda"; File = $renderer; Edits = @(
        @{ Old = 'settings.pointLights, settings.pointShadowLights'
           New = '8, settings.pointShadowLights' }) },
    @{ Name = "svetla: stinicich vic nez svetel"; File = $framePipeline; Edits = @(
        @{ Old = 'std::min(pointShadowLights, submitState.pointLights)'
           New = 'pointShadowLights' }) },
    @{ Name = "svetla: opengl druhe smaze stiny"; File = $backendGl; Edits = @(
        @{ Old = 'map && clear)'
           New = 'map)' }) },
    @{ Name = "svetla: d3d12 druhe smaze stiny"; File = $backendD3D12; Edits = @(
        @{ Old = '            if (clear)
            {
                list->Clear'
           New = '            if (true)
            {
                list->Clear' }) },
    @{ Name = "svetla: opengl zapise vse na zacatek"; File = $geometryGl; Edits = @(
        @{ Old = 'int64_t(index * sizeof(light))'
           New = 'int64_t(0)' }) },
    @{ Name = "svetla: d3d12 zapise vse na zacatek"; File = $geometryD3D12; Edits = @(
        @{ Old = 'lightList[index] = light;'
           New = 'lightList[0] = light;' }) },
    @{ Name = "svetla: opengl bez bufferu nic nenavaze"; File = $geometryGl; Edits = @(
        @{ Old = 'lightBuffer ? lightBuffer : mesh.positions'
           New = 'lightBuffer' }) },
    @{ Name = "svetla: opengl silne zmeni odstin"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'return light / max(1.0, max(light.r, max(light.g, light.b)));'
           New = 'return min(light, vec3(1.0));' }) },
    @{ Name = "svetla: opengl sviti i zezadu"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'float facing = -dot(away, n);'
           New = 'float facing = abs(dot(away, n));' }) },
    @{ Name = "svetla: opengl bez posunu od plochy"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'away + n * (5.0 * look.z * sqrt(distance2) / u[29].y)'
           New = 'away' }) },
    @{ Name = "svetla: opengl neslabne"; File = $glslMeshFragment; Edits = @(
        @{ Old = '(1.0 - s2) * (1.0 - s2) / (1.0 + 12.0 * s2) * facing'
           New = 'facing' }) },
    @{ Name = "svetla: d3d12 silne zmeni odstin"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'return light / max(1.0, max(light.r, max(light.g, light.b)));'
           New = 'return min(light, 1.0);' }) },
    @{ Name = "svetla: d3d12 sviti i zezadu"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'float facing = -dot(away, n);'
           New = 'float facing = abs(dot(away, n));' }) },
    @{ Name = "svetla: d3d12 bez posunu od plochy"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'away + n * (5.0 * look.z * sqrt(distance2) / u[29].y)'
           New = 'away' }) },
    @{ Name = "svetla: d3d12 neslabne"; File = $hlslMeshPixel; Edits = @(
        @{ Old = '(1.0 - s2) * (1.0 - s2) / (1.0 + 12.0 * s2) * facing'
           New = 'facing' }) },
    @{ Name = "svetla: d3d12 po zachyceni ctou cizi pamet"; File = $backendD3D12; Edits = @(
        @{ Old = 'geometry.memoryReset();'
           New = '' }) },
    @{ Name = "svetla: d3d12 dalsi svetlo se nenahraje"; File = $geometryD3D12; Edits = @(
        @{ Old = 'lights = {};   // zapsana kresleni si nechaji svuj kousek'
           New = '' }) },
    @{ Name = "svetla: kresli se i stena mimo zaber"; File = $submit; Edits = @(
        @{ Old = 'if (lightOutside(before, light, int(face.face)))'
           New = 'if (false)' }) },
    @{ Name = "svetla: vzdalenost od svetla misto od kamery"; File = $submit; Edits = @(
        @{ Old = 'submitStaticSet(set, view, &face);'
           New = 'submitStaticSet(set, face.lightView(), &face);' }) },
    @{ Name = "svetla: stin i bez mapy"; File = $submit; Edits = @(
        @{ Old = 'if (known && map != TARGET_INVALID &&'
           New = 'if (known &&' }) },
    @{ Name = "svetla: neznama sada vrha"; File = $submit; Edits = @(
        @{ Old = 'if (known && map != TARGET_INVALID &&'
           New = 'if (map != TARGET_INVALID &&' }) },
    @{ Name = "svetla: o jedno vic, nez se vejde"; File = $submit; Edits = @(
        @{ Old = 'now.pointLights.count >= r.state.pointLights)'
           New = 'now.pointLights.count > r.state.pointLights)' }) },
    @{ Name = "svetla: mala stena prijde o okraj"; File = "GLibpp\src\Engine\Render\PointLight.h"; Edits = @(
        @{ Old = '1.5f * radius) / inner(tileSize);'
           New = '1.5f * radius);' }) },
    @{ Name = "svetla: nulova stena mapu chce"; File = $framePipeline; Edits = @(
        @{ Old = '&& pointShadowTile >= PointLights::kMinTileSize)'
           New = ')' }) },
    @{ Name = "svetla: prilis velka mapa projde"; File = $framePipeline; Edits = @(
        @{ Old = 'if (std::max(width64, height64) > PointLights::kMaxMapSize)'
           New = 'if (false)' }) },
    @{ Name = "svetla: opengl mapa stinu se nenavaze"; File = $geometryGl; Edits = @(
        @{ Old = 'api.BindTextureUnit(2, pointShadows);'
           New = '' }) },
    @{ Name = "svetla: opengl jina blizka rovina"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'min(look.w, 0.5 * range);   // PointLight::shadowNear'
           New = 'min(0.2, 0.5 * range);' }) },
    @{ Name = "svetla: d3d12 jina blizka rovina"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'min(look.w, 0.5 * range);   // PointLight::shadowNear'
           New = 'min(0.2, 0.5 * range);' }) },
    @{ Name = "pohled: panel bodovych svetel pres mapu slunce"; File = "GLibpp\src\Engine\Render\SplitView.h"; Edits = @(
        @{ Old = 'height - top - below };'
           New = 'height - top };' }) },
    @{ Name = "pohled: stary panel bodovych svetel"; File = $framePipeline; Edits = @(
        @{ Old = 'submitState.pointShadowRange = 0.0f;'
           New = '' }) },
    @{ Name = "pohled: opengl bodova svetla bez prepoctu"; File = "GLibpp\src\Engine\Render\Backend\OpenGL\Shaders\ShadowPanel.frag"; Edits = @(
        @{ Old = 'u[2].x / (u[2].y - d * (u[2].y - u[2].x))'
           New = 'd' }) },
    @{ Name = "pohled: d3d12 bodova svetla bez prepoctu"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\ShadowPanel.ps.hlsl"; Edits = @(
        @{ Old = 'u[2].x / (u[2].y - d * (u[2].y - u[2].x))'
           New = 'd' }) },
    @{ Name = "sito: material se do stavu nedostane"; File = $submit; Edits = @(
        @{ Old = 'drawingState.shadowOpacity = material.shadowOpacity;'
           New = '' }) },
    @{ Name = "sito: karta ho nedostane"; File = $drawConstants; Edits = @(
        @{ Old = 'u[9][0] = drawingState.shadowOpacity;'
           New = 'u[9][0] = 1.0f;' }) },
    @{ Name = "sito: dva objekty zakryji tytez texely"; File = $drawConstants; Edits = @(
        @{ Old = 'return float(mixed % 9u);'
           New = 'return 0.0f;' }) },
    @{ Name = "sito: d3d12 bez alfa testu se nepouzije"; File = $geometryD3D12; Edits = @(
        @{ Old = 'drawingState.shadowOpacity < 1.0f || (drawingState.alphaTest'
           New = '(drawingState.alphaTest' }) },
    @{ Name = "sito: opengl plochy meshe zakryji tytez texely"; File = "GLibpp\src\Engine\Render\Backend\OpenGL\Shaders\Mesh.vert"; Edits = @(
        @{ Old = '+ float(id / 6u % 9u * 4u)'
           New = '' }) },
    @{ Name = "sito: d3d12 plochy meshe zakryji tytez texely"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshVertex.hlsli"; Edits = @(
        @{ Old = '+ float(id / 6 % 9 * 4)'
           New = '' }) },
    @{ Name = "sito: opengl jiny rozmer nez cteni mapy"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'ivec2(position) % 3'
           New = 'ivec2(position) / 2 % 3' }) },
    @{ Name = "sito: d3d12 jiny rozmer nez cteni mapy"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'int2(position) % 3'
           New = 'int2(position) / 2 % 3' }) },
    @{ Name = "svetla: vysoka mapa se nerozdeli vedle sebe"; File = "GLibpp\src\Engine\Render\PointLight.h"; Edits = @(
        @{ Old = 'while (row < fits &&'
           New = 'while (false && row < fits &&' }) },
    @{ Name = "sito: pasmo se posouva po jednom texelu"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 'kSieveTexels = 3;'
           New = 'kSieveTexels = 1;' }) },
    @{ Name = "sito: propustne se kresli"; File = $submit; Edits = @(
        @{ Old = '|| !(material.shadowOpacity > 0.0f))'
           New = ')' }) },
    @{ Name = "svetla: velke steny se nevejdou"; File = "GLibpp\src\Engine\Render\PointLight.h"; Edits = @(
        @{ Old = 'std::min(PointShadowFace::kFaces, fits)'
           New = 'PointShadowFace::kFaces' }) },
    @{ Name = "rub: d3d12 opacna orientace"; File = $geometryD3D12; Edits = @(
        @{ Old = 'FrontCounterClockwise = TRUE;'
           New = 'FrontCounterClockwise = FALSE;' }) },
    @{ Name = "rub: d3d12 michani ho kresli"; File = $geometryD3D12; Edits = @(
        @{ Old = 'make({ .depth = true, .blend = true, .cull = cull })'
           New = 'make({ .depth = true, .blend = true })' }) },
    @{ Name = "rub: opengl ho vynecha i v mape stinu"; File = "GLibpp\src\Engine\Render\Backend\OpenGL\GeometryPipelineGL.h"; Edits = @(
        @{ Old = 'drawingState.cullBack && color && !wired'
           New = 'drawingState.cullBack && !wired' }) },
    @{ Name = "rub: opengl nevraci stav"; File = "GLibpp\src\Engine\Render\Backend\OpenGL\GeometryPipelineGL.h"; Edits = @(
        @{ Old = 'api.Disable(gl::kCullFace);'
           New = '(void)cull;' }) },
    @{ Name = "rub: dib vynecha lic"; File = "GLibpp\src\Engine\Render\Backend\DIB\GeometryPipelineDIB.h"; Edits = @(
        @{ Old = 'if (alongRay >= 0.0f)'
           New = 'if (alongRay <= 0.0f)' }) },
    @{ Name = "rub: dib vynecha i drat"; File = "GLibpp\src\Engine\Render\Backend\DIB\GeometryPipelineDIB.h"; Edits = @(
        @{ Old = 'drawingState.cullBack && !wiredFlag,'
           New = 'drawingState.cullBack,' }) },
    @{ Name = "rub: nepreda se z materialu"; File = $submit; Edits = @(
        @{ Old = 'drawingState.cullBack = material.cullBack;'
           New = '' }) },
    @{ Name = "odlesk: opengl rub se leskne"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'mirror * peak * clamp(kEdgeOn * dot(n, toEye), 0.0, 1.0)'
           New = 'mirror * peak' }) },
    @{ Name = "odlesk: opengl bez Fresnela"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'float mirror = u[33].x + (1.0 - u[33].x) * grazing * grazing * grazing * grazing * grazing;'
           New = 'float mirror = u[33].x;' }) },
    @{ Name = "odlesk: opengl ostrejsi neni jasnejsi"; File = $glslMeshFragment; Edits = @(
        @{ Old = ' * (power + 8.0) / 8.0;'
           New = ';' }) },
    @{ Name = "odlesk: opengl slunce sviti i ve stinu"; File = $glslMeshFragment; Edits = @(
        @{ Old = '(sun * reaching * glint('
           New = '(sun * glint(' }) },
    @{ Name = "odlesk: opengl bodove svetlo bez utlumu a stinu"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'color.rgb * level * glint('
           New = 'color.rgb * glint(' }) },
    @{ Name = "odlesk: opengl bodove svetlo mapu necte"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'glint(relief, n, -away'
           New = 'glint(n, n, -away' }) },
    @{ Name = "odlesk: opengl slunce mapu necte"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'glint(relief.xyz, n, u[1]'
           New = 'glint(n, n, u[1]' }) },
    @{ Name = "odlesk: opengl slite nerovnosti ho nerozsiri"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'u[33].y * relief.w / (relief.w + u[33].y * (1.0 - relief.w));'
           New = 'u[33].y;' }) },
    @{ Name = "odlesk: opengl kamera v jinem prostoru nez svetlo"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'normalize(vec3(u[30].w, u[31].w, u[32].w) - p)'
           New = 'normalize(-p)' }) },
    @{ Name = "odlesk: opengl sila mapy ho nemeni"; File = $glslMeshFragment; Edits = @(
        @{ Old = ' + 0.008, 1.0)) * u[1].w * u[1].w,'
           New = ' + 0.008, 1.0)),' }) },
    @{ Name = "odlesk: opengl normaly vrcholu nebere"; File = $glslMeshVertex; Edits = @(
        @{ Old = 'u[1].w != 0.0 || u[33].x != 0.0) && u[4].w'
           New = 'u[1].w != 0.0) && u[4].w' }) },
    @{ Name = "odlesk: d3d12 rub se leskne"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'mirror * peak * saturate(kEdgeOn * dot(n, toEye))'
           New = 'mirror * peak' }) },
    @{ Name = "odlesk: d3d12 bez Fresnela"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'float mirror = u[33].x + (1.0 - u[33].x) * grazing * grazing * grazing * grazing * grazing;'
           New = 'float mirror = u[33].x;' }) },
    @{ Name = "odlesk: d3d12 ostrejsi neni jasnejsi"; File = $hlslMeshPixel; Edits = @(
        @{ Old = ' * (power + 8.0) / 8.0;'
           New = ';' }) },
    @{ Name = "odlesk: d3d12 slunce sviti i ve stinu"; File = $hlslMeshPixel; Edits = @(
        @{ Old = '(sun * reaching * glint('
           New = '(sun * glint(' }) },
    @{ Name = "odlesk: d3d12 bodove svetlo bez utlumu a stinu"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'color.rgb * level * glint('
           New = 'color.rgb * glint(' }) },
    @{ Name = "odlesk: d3d12 bodove svetlo mapu necte"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'glint(relief, n, -away'
           New = 'glint(n, n, -away' }) },
    @{ Name = "odlesk: d3d12 slunce mapu necte"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'glint(relief.xyz, n, u[1]'
           New = 'glint(n, n, u[1]' }) },
    @{ Name = "odlesk: d3d12 slite nerovnosti ho nerozsiri"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'u[33].y * relief.w / (relief.w + u[33].y * (1.0 - relief.w));'
           New = 'u[33].y;' }) },
    @{ Name = "odlesk: d3d12 kamera v jinem prostoru nez svetlo"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'normalize(float3(u[30].w, u[31].w, u[32].w) - p)'
           New = 'normalize(-p)' }) },
    @{ Name = "odlesk: d3d12 sila mapy ho nemeni"; File = $hlslMeshPixel; Edits = @(
        @{ Old = ' + 0.008, 1.0)) * u[1].w * u[1].w,'
           New = ' + 0.008, 1.0)),' }) },
    @{ Name = "odlesk: d3d12 normaly vrcholu nebere"; File = $hlslMeshVertex; Edits = @(
        @{ Old = 'u[1].w != 0.0 || u[33].x != 0.0) && u[4].w'
           New = 'u[1].w != 0.0) && u[4].w' }) },
    @{ Name = "odlesk: drateny model se leskne"; File = $drawConstants; Edits = @(
        @{ Old = 'lit ? std::clamp(drawingState.specular, 0.0f, 1.0f) : 0.0f'
           New = 'std::clamp(drawingState.specular, 0.0f, 1.0f)' }) },
    @{ Name = "odlesk: zaporna sila ztmavi"; File = $drawConstants; Edits = @(
        @{ Old = 'std::clamp(drawingState.specular, 0.0f, 1.0f)'
           New = 'drawingState.specular' }) },
    @{ Name = "odlesk: ostrost bez mezi"; File = $drawConstants; Edits = @(
        @{ Old = 'std::clamp(drawingState.shininess, 1.0f, 1000.0f)'
           New = 'drawingState.shininess' }) },
    @{ Name = "odlesk: vypinac nic nedela"; File = $submit; Edits = @(
        @{ Old = 'specular ? material.specular : 0.0f'
           New = 'material.specular' }) },
    @{ Name = "odlesk: nekonecny projde"; File = $resourceManager; Edits = @(
        @{ Old = '
                && std::isfinite(material.specular)
                && std::isfinite(material.shininess)
'
           New = "`n" }) },
    @{ Name = "zkresleni: zaporne projde"; File = $resourceManager; Edits = @(
        @{ Old = ' && material.distortion >= 0.0f'
           New = '' }) },
    @{ Name = "zkresleni: nepreda se z materialu"; File = $submit; Edits = @(
        @{ Old = 'drawingState.distortion = material.distortion;'
           New = '' }) },
    @{ Name = "zkresleni: vypne ho setNormalMaps"; File = $submit; Edits = @(
        @{ Old = '(normalMaps || (material.distortion > 0.0f && material.blend))'
           New = 'normalMaps' }) },
    @{ Name = "zkresleni: svisle obracene"; File = $drawConstants; Edits = @(
        @{ Old = 'const float pixelsDown = -0.5f'
           New = 'const float pixelsDown = 0.5f' }) },
    @{ Name = "zkresleni: nezavisi na sirce viewportu"; File = $drawConstants; Edits = @(
        @{ Old = 'const float pixelsAcross = 0.5f * float(area.width)'
           New = 'const float pixelsAcross = 0.5f * float(width)' }) },
    @{ Name = "zkresleni: sahne vlevo mimo viewport"; File = $drawConstants; Edits = @(
        @{ Old = 'set(u[kDistortionRow + 1], float(area.x) + 0.5f'
           New = 'set(u[kDistortionRow + 1], 0.5f' }) },
    @{ Name = "zkresleni: opengl nezmensi se vzdalenosti"; File = $glslMeshFragment; Edits = @(
        @{ Old = ' * u[35].xy * gl_FragCoord.w'
           New = ' * u[35].xy' }) },
    @{ Name = "zkresleni: opengl alfa posun nezmensi"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'shift * amount'
           New = 'shift' }) },
    @{ Name = "zkresleni: opengl posune i to, co je pred povrchem"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'u[35].z != 0.0 && '
           New = 'u[35].z < 0.0 && ' }) },
    @{ Name = "zkresleni: d3d12 nezmensi se vzdalenosti"; File = $hlslMeshPixel; Edits = @(
        @{ Old = ' * u[35].xy / v.position.w'
           New = ' * u[35].xy' }) },
    @{ Name = "zkresleni: d3d12 alfa posun nezmensi"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'shift * amount'
           New = 'shift' }) },
    @{ Name = "zkresleni: d3d12 posune i to, co je pred povrchem"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'u[35].z != 0.0 && '
           New = 'u[35].z < 0.0 && ' }) },
    @{ Name = "druha vrstva: zaporna projde"; File = $resourceManager; Edits = @(
        @{ Old = ' && material.secondNormalScale >= 0.0f'
           New = '' }) },
    @{ Name = "druha vrstva: meritko se nepreda z materialu"; File = $submit; Edits = @(
        @{ Old = 'drawingState.secondNormalScale = material.secondNormalScale;'
           New = '' }) },
    @{ Name = "druha vrstva: stoji"; File = $submit; Edits = @(
        @{ Old = 'material.secondNormalMotion.at(motionTime)'
           New = 'material.secondNormalMotion.at(0.0)' }) },
    @{ Name = "druha vrstva: jede s prvni (U)"; File = $drawConstants; Edits = @(
        @{ Old = ' - drawingState.uvOffset.u * scale'
           New = '' }) },
    @{ Name = "druha vrstva: jede s prvni (V)"; File = $drawConstants; Edits = @(
        @{ Old = ' - drawingState.uvOffset.v * scale'
           New = '' }) },
    @{ Name = "druha vrstva: opengl nema meritko"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'uv * u[37].x + u[37].yz'
           New = 'uv + u[37].yz' }) },
    @{ Name = "druha vrstva: opengl sklon nahradi misto secteni"; File = $glslMeshFragment; Edits = @(
        @{ Old = '(map.xy + second.xy, map.z * second.z)'
           New = '(second.xy, second.z)' }) },
    @{ Name = "druha vrstva: opengl rovna vrstva sklon zmensi"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'map.z * second.z)'
           New = 'map.z + second.z)' }) },
    @{ Name = "druha vrstva: d3d12 nema meritko"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'uv * u[37].x + u[37].yz'
           New = 'uv + u[37].yz' }) },
    @{ Name = "druha vrstva: d3d12 sklon nahradi misto secteni"; File = $hlslMeshPixel; Edits = @(
        @{ Old = '(map.xy + second.xy, map.z * second.z)'
           New = '(second.xy, second.z)' }) },
    @{ Name = "druha vrstva: d3d12 rovna vrstva sklon zmensi"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'map.z * second.z)'
           New = 'map.z + second.z)' }) },
    @{ Name = "faze pohybu: command ji zahodi"; File = $drawCommand; Edits = @(
        @{ Old = 'instance.color, instance.motionPhase };'
           New = 'instance.color, 0.0f };' }) },
    @{ Name = "faze pohybu: davka ji nerozlisi"; File = $submit; Edits = @(
        @{ Old = 'if (draw.motionPhase != head.motionPhase && '
           New = 'if (false && ' }) },
    @{ Name = "faze pohybu: deli davky i bez pohybu"; File = $submit; Edits = @(
        @{ Old = ' && material.usedPhase(draw.motionPhase) != phase)'
           New = ')' }) },
    @{ Name = "faze pohybu: useky sady ji nerozlisi"; File = $staticSet; Edits = @(
        @{ Old = 'material.index, material.generation, phase);'
           New = 'material.index, material.generation, 0.0f);' }) },
    @{ Name = "faze pohybu: usek sady ji nepouzije"; File = $submit; Edits = @(
        @{ Old = 'bindMaterial(material, run.motionPhase);'
           New = 'bindMaterial(material, 0.0f);' }) },
    @{ Name = "faze pohybu: pruhledna polozka sady ji nepouzije"; File = $submit; Edits = @(
        @{ Old = 'bindMaterial(material, item.motionPhase);'
           New = 'bindMaterial(material, 0.0f);' }) },
    @{ Name = "faze pohybu: neplatna projde"; File = "GLibpp\src\Engine\Assets\Material.h"; Edits = @(
        @{ Old = 'textureMoves && std::isfinite(phase)'
           New = 'textureMoves' }) },
    @{ Name = "faze pohybu: jen pro prvni vrstvu"; File = "GLibpp\src\Engine\Assets\Material.h"; Edits = @(
        @{ Old = 'motion.moves() || (secondNormalScale > 0.0f && secondNormalMotion.moves())'
           New = 'motion.moves()' }) },
    @{ Name = "faze pohybu: vypnuta druha vrstva deli davky"; File = "GLibpp\src\Engine\Assets\Material.h"; Edits = @(
        @{ Old = '(secondNormalScale > 0.0f && secondNormalMotion.moves())'
           New = 'secondNormalMotion.moves()' }) },

    @{ Name = "parallax: posun na druhou stranu"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'float3 slide = (look + n * facing)'
           New = 'float3 slide = -(look + n * facing)' }) },
    @{ Name = "parallax: vyska naopak"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'float gap = 1.0 - normalMap.SampleLevel(filtered, uv + reach * ray, level).a - ray;'
           New = 'float gap = normalMap.SampleLevel(filtered, uv + reach * ray, level).a - ray;' }) },
    @{ Name = "parallax: bez hledani prekazky"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'if (gap <= 0.0)'
           New = 'if (false)' }) },
    @{ Name = "parallax: mezi kroky se nedopocita"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'lerp(before, ray, part)'
           New = 'ray' }) },
    @{ Name = "parallax: v dalce nezmizi"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'depth *= saturate(depth / pixelSize - 1.0);'
           New = '' }) },
    @{ Name = "parallax: plati i s alfa testem"; File = $drawConstants; Edits = @(
        @{ Old = 'if (u[1][3] != 0.0f && !drawingState.alphaTest &&'
           New = 'if (u[1][3] != 0.0f &&' }) },
    @{ Name = "parallax: jednotkou je hustsi smer"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'float widths = length(alongU);'
           New = 'float widths = max(length(alongU), length(alongV));' }) },
    @{ Name = "parallax: bez perspektivy paprsky ze stredu"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'float3 look = u[37].w > 0.0 ? normalize(p) : float3(0.0, 0.0, -1.0);'
           New = 'float3 look = normalize(p);' }) },
    @{ Name = "parallax: plati i se zkreslenim"; File = $drawConstants; Edits = @(
        @{ Old = '!drawingState.alphaTest && !drawingState.distorts(wired))'
           New = '!drawingState.alphaTest)' }) },
    @{ Name = "parallax: hloubka neni omezena"; File = $drawConstants; Edits = @(
        @{ Old = 'std::min(drawingState.parallaxDepth, 1.0f)'
           New = 'drawingState.parallaxDepth' }) },
    @{ Name = "parallax: zaporna hloubka materialu projde"; File = $resources; Edits = @(
        @{ Old = 'std::isfinite(material.parallaxDepth) && material.parallaxDepth >= 0.0f'
           New = 'std::isfinite(material.parallaxDepth)' }) },
    @{ Name = "parallax: SetParallax se neuplatni"; File = $submit; Edits = @(
        @{ Old = 'material.parallaxDepth * parallaxScale'
           New = 'material.parallaxDepth' }) },
    @{ Name = "parallax: zaporne meritko projde"; File = "GLibpp\src\Engine\Render\DrawCommand.h"; Edits = @(
        @{ Old = 'const bool valid = scale >= 0.0f && std::isfinite(scale);'
           New = 'const bool valid = std::isfinite(scale);' }) },
    @{ Name = "posunuti: namerena mapa od pocatku"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = '(p.xz - u[40].xy) * u[40].zw'
           New = 'p.xz * u[40].zw' }) },
    @{ Name = "posunuti: namereny povrch se neposouva"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = 'p.y += u[41].x * shown * (surveyed.a - 0.5);'
           New = '' }) },
    @{ Name = "posunuti: namereny povrch se nedeli bez smeru"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.hs.hlsli"; Edits = @(
        @{ Old = '!measures() && !any(a.push)'
           New = '!any(a.push)' }) },
    @{ Name = "posunuti: normala z mapy se necte"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = 'samples() != 0 && dot(up, up) > 0.1'
           New = 'false' }) },
    @{ Name = "posunuti: seda v mape je normala"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = '&& dot(up, up) > 0.1'
           New = '' }) },
    @{ Name = "posunuti: normala z mapy bez otoceni modelu"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = 'normalize(measured)'
           New = 'normalize(up)' }) },
    @{ Name = "posunuti: hrubost namereny povrch nahradi"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = 'p += push * (amount * (here - 0.5));'
           New = 'p = original + push * (amount * (here - 0.5));' }) },
    @{ Name = "posunuti: namereny povrch za dosahem"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = 'p.y += u[41].x * shown *'
           New = 'p.y += u[41].x *' }) },
    @{ Name = "posunuti: namereny povrch se nepreda"; File = $submit; Edits = @(
        @{ Old = 'drawingState.measured = material.vertexShader->displaceable ? material.measured : Assets::Material::MeasuredSurface{};'
           New = '' }) },
    @{ Name = "posunuti: namereny povrch ze sady se deli i za dosahem"; File = $submit; Edits = @(
        @{ Old = 'drawingState.measured.heightRange = wanted ? measuredRange : 0.0f;'
           New = '' }) },
    @{ Name = "posunuti: namereny povrch se zapornou sirkou"; File = $resources; Edits = @(
        @{ Old = 'std::isnormal(size) && size > 0.0f'
           New = 'std::isnormal(size)' }) },
    @{ Name = "posunuti: namerena mapa se smi menit"; File = $resources; Edits = @(
        @{ Old = '&& !textures.get(measured.map).dynamic'
           New = '' }) },
    @{ Name = "posunuti: namerena mapa se na okraji opakuje"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = 'survey.SampleLevel(held,'
           New = 'survey.SampleLevel(repeated,' }) },
    @{ Name = "posunuti: namerena mapa s prohozenou sirkou a hloubkou"; File = $drawConstants; Edits = @(
        @{ Old = '1.0f / measured.width, 1.0f / measured.depth'
           New = '1.0f / measured.depth, 1.0f / measured.width' }) },
    @{ Name = "posunuti: namereny povrch s jakoukoli hloubkou"; File = $resources; Edits = @(
        @{ Old = ' && positive(measured.depth)'
           New = '' }) },
    @{ Name = "posunuti: namereny povrch s neplatnym z"; File = $resources; Edits = @(
        @{ Old = ' && std::isfinite(measured.z)'
           New = '' }) },
    @{ Name = "posunuti: blizky namereny kus po vzdalenem"; File = $submit; Edits = @(
        @{ Old = 'wanted ? measuredRange : 0.0f'
           New = '0.0f' }) },
    @{ Name = "posunuti: pruhledny namereny povrch i za dosahem"; File = $submit; Edits = @(
        @{ Old = '                        drawingState.measured.heightRange = 0.0f;'
           New = '' }) },
    @{ Name = "posunuti: obalka bez namereneho povrchu"; File = $resources; Edits = @(
        @{ Old = ' + material.measured.heightRange'
           New = '' }) },
    @{ Name = "posunuti: chybejici namerena mapa se cte"; File = "GLibpp\src\Engine\Render\Backend\D3D12\GeometryPipelineD3D12.h"; Edits = @(
        @{ Old = 'constants.u[kMeasuredRow + 1][0] = 0.0f;'
           New = '' }) },
    @{ Name = "posunuti: trojuhelnik se odrizne bez namerene vysky"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.hs.hlsli"; Edits = @(
        @{ Old = 'float3(0.0, 0.5 * u[41].x, 0.0)'
           New = 'float3(0.0, 0.0, 0.0)' }) },
    @{ Name = "konzole: nabidka bez soucasnych hodnot"; File = "GLibpp\src\Engine\Host\Commands.h"; Edits = @(
        @{ Old = 'describeCurrentValues(world, words, options);'
           New = '' }) },
    @{ Name = "konzole: v nabidce hodnot je nastaveno vsechno"; File = "GLibpp\src\Engine\Host\Commands.h"; Edits = @(
        @{ Old = 'entry->current && entry->current(world) == choice'
           New = 'entry->current != nullptr' }) },
    @{ Name = "posunuti: bez vertex shaderu klienta"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = 'Vertex placed = vertexPosition(float4(p, 1.0), custom, instance);'
           New = 'Vertex placed = transformed(float4(p, 1.0), instance);' }) },
    @{ Name = "posunuti: material s vertex shaderem, ktery ho nedovoli"; File = $submit; Edits = @(
        @{ Old = 'material.vertexShader->displaceable ? material.displacement * displacement.scale : 0.0f'
           New = 'material.displacement * displacement.scale' }) },
    @{ Name = "posunuti: kDisplaceable se necte"; File = "GLibpp\src\Engine\Assets\VertexProgram.h"; Edits = @(
        @{ Old = 'return S::kDisplaceable;'
           New = 'return false;' }) },
    @{ Name = "posunuti: plati s kazdym vertex shaderem"; File = "GLibpp\src\Engine\Render\Backend\D3D12\BackendD3D12.h"; Edits = @(
        @{ Old = ' || !drawingState.vertexShader->displaceable'
           New = '' }) },
    @{ Name = "posunuti: pozdejsi vertex shader bez pipeline"; File = "GLibpp\src\Engine\Render\Backend\D3D12\GeometryPipelineD3D12.h"; Edits = @(
        @{ Old = 'if (displacing && shader.displaceable)'
           New = 'if (false)' }) },
    @{ Name = "posunuti: nic se nedeli"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.hs.hlsli"; Edits = @(
        @{ Old = 'return clamp(size / partLength(nearest), 1.0, kMostParts);'
           New = 'return 1.0;' }) },
    @{ Name = "posunuti: nove trojuhelniky rubem"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.hs.hlsli"; Edits = @(
        @{ Old = 'triangle_cw'
           New = 'triangle_ccw' }) },
    @{ Name = "posunuti: deli se i hrana s nulami"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.hs.hlsli"; Edits = @(
        @{ Old = 'if (!measures() && !any(a.push) && !any(b.push))'
           New = 'if (false)' }) },
    @{ Name = "posunuti: kus sady se odreze podle meshe"; File = $submit; Edits = @(
        @{ Old = 'resources.drawnBounds(run.mesh, material)'
           New = 'resources.meshBounds(run.mesh)' }) },
    @{ Name = "posunuti: pruhledna polozka se odreze podle meshe"; File = $submit; Edits = @(
        @{ Old = 'resources.drawnBounds(item.mesh, material)'
           New = 'resources.meshBounds(item.mesh)' }) },
    @{ Name = "posunuti: za dosahem se deli dal"; File = $submit; Edits = @(
        @{ Old = 'drawingState.displacement = wanted ? displaced : 0.0f;'
           New = 'drawingState.displacement = displaced;' }) },
    @{ Name = "posunuti: dynamicka mapa vysek projde"; File = $resources; Edits = @(
        @{ Old = '|| !textures.get(material.displacementMap).dynamic'
           New = '|| true' }) },
    @{ Name = "posunuti: na druhou stranu"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = 'p += push * (amount * (here - 0.5));'
           New = 'p -= push * (amount * (here - 0.5));' }) },
    @{ Name = "posunuti: nula v mape je puvodni povrch"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = '(amount * (here - 0.5))'
           New = '(amount * here)' }) },
    @{ Name = "posunuti: osa X cte mapu naopak"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = 'heights.SampleLevel(repeated, at.zy, level)'
           New = 'heights.SampleLevel(repeated, at.yz, level)' }) },
    @{ Name = "posunuti: osa Y cte mapu naopak"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = 'heights.SampleLevel(repeated, at.xz, level)'
           New = 'heights.SampleLevel(repeated, at.zx, level)' }) },
    @{ Name = "posunuti: normala zustane puvodni"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = 'v.normal = normalize(n - (tilt - n * dot(n, tilt)));'
           New = 'v.normal = n;' }) },
    @{ Name = "posunuti: sklon na druhou stranu"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = 'normalize(n - (tilt - n * dot(n, tilt)))'
           New = 'normalize(n + (tilt - n * dot(n, tilt)))' }) },
    @{ Name = "posunuti: sklon bez meritka modelu"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = 'dot(rows[2].xyz, slope)) / max(scale, 1e-6);'
           New = 'dot(rows[2].xyz, slope));' }) },
    @{ Name = "posunuti: sklon bez sily posunu"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.ds.hlsli"; Edits = @(
        @{ Old = 'amount * length(push) / step'
           New = 'amount / step' }) },
    @{ Name = "posunuti: v dalce neslabne"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.hlsli"; Edits = @(
        @{ Old = 'return saturate(2.0 - 2.0 * distance / u[38].z);'
           New = 'return distance < u[38].z ? 1.0 : 0.0;' }) },
    @{ Name = "posunuti: deleni hrany podle prvniho konce"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.hs.hlsli"; Edits = @(
        @{ Old = 'precise float3 middle = 0.5 * (a.view + b.view);'
           New = 'precise float3 middle = a.view;' }) },
    @{ Name = "posunuti: kraj zaberu bez posunu"; File = "GLibpp\src\Engine\Render\Backend\D3D12\Shaders\MeshDisplaced.hs.hlsli"; Edits = @(
        @{ Old = '* (0.5 * u[38].x);'
           New = '* 0.0;' }) },
    @{ Name = "posunuti: plati i s jinym poctem hodnot"; File = "GLibpp\src\Engine\Render\Backend\D3D12\BackendD3D12.h"; Edits = @(
        @{ Old = 'mesh.customCount != 3'
           New = 'mesh.customCount == 0' }) },
    @{ Name = "posunuti: dosah ve stinu od svetla"; File = $drawConstants; Edits = @(
        @{ Old = 'set(u[kDisplacementRow + 1], viewer.x, viewer.y, viewer.z, 0.0f);'
           New = '(void)viewer;' }) },
    @{ Name = "posunuti: do mapy stinu jde bez pohledu svetla"; File = $drawConstants; Edits = @(
        @{ Old = 'drawingState.vertexShader->moves || drawingState.movesSurface()'
           New = 'drawingState.vertexShader->moves' }) },
    @{ Name = "posunuti: kamera ve stinovem pruchodu bez otoceni"; File = "GLibpp\src\Engine\Render\DrawingState.h"; Edits = @(
        @{ Old = 'shadowViewer = Vec4(-(view.at(0, 0) * x + view.at(1, 0) * y + view.at(2, 0) * z),'
           New = 'shadowViewer = Vec4(-x,' }) },
    @{ Name = "posunuti: obalka bez posunu"; File = $resources; Edits = @(
        @{ Old = 'bounds.max.x + most'
           New = 'bounds.max.x' }) },
    @{ Name = "posunuti: staticka sada ma obalku bez posunu"; File = $resources; Edits = @(
        @{ Old = 'return drawnBounds(instance.mesh, materialGet(instance.material));'
           New = 'return meshBounds(instance.mesh);' }) },
    @{ Name = "posunuti: SetDisplacement se neuplatni"; File = $submit; Edits = @(
        @{ Old = 'material.displacement * displacement.scale'
           New = 'material.displacement' }) },
    @{ Name = "posunuti: nasobek neni omezeny"; File = "GLibpp\src\Engine\Render\Displacement.h"; Edits = @(
        @{ Old = 'std::clamp(scale, 0.0f, kLargestScale)'
           New = 'std::max(scale, 0.0f)' }) },
    @{ Name = "posunuti: nulovy dosah projde"; File = "GLibpp\src\Engine\Render\Displacement.h"; Edits = @(
        @{ Old = '&& reach > 0.0f'
           New = '&& reach >= 0.0f' }) },
    @{ Name = "posunuti: zaporne posunuti projde"; File = $resources; Edits = @(
        @{ Old = 'std::isfinite(material.displacement) && material.displacement >= 0.0f'
           New = 'std::isfinite(material.displacement)' }) },
    @{ Name = "posunuti: opakovani ve scene muze byt nula"; File = "GLibpp\src\Engine\Assets\SceneReader.cpp"; Edits = @(
        @{ Old = 'value.realIn(0.01f, 100000.0f)'
           New = 'value.realIn(0.0f, 100000.0f)' }) },

    @{ Name = "zkresleni: bez michani drzi normalovou mapu"; File = $submit; Edits = @(
        @{ Old = '(material.distortion > 0.0f && material.blend)'
           New = 'material.distortion > 0.0f' }) },

    @{ Name = "zkresleni: sahne vpravo mimo viewport"; File = $drawConstants; Edits = @(
        @{ Old = 'right - 0.5f, bottom - 0.5f)'
           New = 'float(width) - 0.5f, bottom - 0.5f)' }) },

    @{ Name = "zkresleni: opengl kopie se po kresleni neobnovi"; File = $backendGl; Edits = @(
        @{ Old = "else if (color)`n            {`n                behindOf = nullptr;"
           New = "else if (color)`n            {" }) },

    @{ Name = "zkresleni: opengl kopie se po osach neobnovi"; File = $backendGl; Edits = @(
        @{ Old = "behindOf = nullptr;`n                geometry.drawAxis"
           New = 'geometry.drawAxis' }) },

    @{ Name = "zkresleni: opengl kopie se po smazani neobnovi"; File = $backendGl; Edits = @(
        @{ Old = "behindOf = nullptr;`n                const Core::Color& c"
           New = 'const Core::Color& c' }) },

    @{ Name = "zkresleni: d3d12 kopie se po smazani neobnovi"; File = "GLibpp\src\Engine\Render\Backend\D3D12\BackendD3D12.h"; Edits = @(
        @{ Old = "behindOf = nullptr;`n                const Core::Color& c = drawingState.clearColor;"
           New = 'const Core::Color& c = drawingState.clearColor;' }) },

    @{ Name = "zkresleni: opengl kopiruje pokazde"; File = $backendGl; Edits = @(
        @{ Old = 'if (behindOf == &color)'
           New = 'if (false)' }) },

    @{ Name = "zkresleni: opengl kresli i shader bez svetla"; File = $backendGl; Edits = @(
        @{ Old = 'Assets::usesNormalMap(drawingState.fragmentShader) && '
           New = '' }) },

    @{ Name = "zkresleni: d3d12 kopie se po kresleni neobnovi"; File = "GLibpp\src\Engine\Render\Backend\D3D12\BackendD3D12.h"; Edits = @(
        @{ Old = "else if (color)`n            {`n                behindOf = nullptr;"
           New = "else if (color)`n            {" }) },

    @{ Name = "zkresleni: d3d12 kopie se po osach neobnovi"; File = "GLibpp\src\Engine\Render\Backend\D3D12\BackendD3D12.h"; Edits = @(
        @{ Old = "behindOf = nullptr;`n                geometry.drawAxis"
           New = 'geometry.drawAxis' }) },

    @{ Name = "zkresleni: d3d12 kopiruje pokazde"; File = "GLibpp\src\Engine\Render\Backend\D3D12\BackendD3D12.h"; Edits = @(
        @{ Old = 'if (behindOf == &color)'
           New = 'if (false)' }) },

    @{ Name = "zkresleni: d3d12 kresli i shader bez svetla"; File = "GLibpp\src\Engine\Render\Backend\D3D12\BackendD3D12.h"; Edits = @(
        @{ Old = 'Assets::usesNormalMap(drawingState.fragmentShader) && '
           New = '' }) },

    @{ Name = "zkresleni: backend, ktery ho neumi, povrch nakresli"; File = "GLibpp\src\Engine\Render\Backend\Common\GuardedBackend.h"; Edits = @(
        @{ Old = "if (drawingState.distorts(wiredFlag))`n                {`n                    return;`n                }`n            }`n            try`n            {`n                backend.drawMesh("
           New = "if (false)`n                {`n                    return;`n                }`n            }`n            try`n            {`n                backend.drawMesh(" }) },

    @{ Name = "ztraceni u kamery: zacatek bliz nez konec projde"; File = $resourceManager; Edits = @(
        @{ Old = '
                && material.nearFadeEnd < material.nearFadeStart);'
           New = ');' }) },
    @{ Name = "ztraceni u kamery: zaporny konec projde"; File = $resourceManager; Edits = @(
        @{ Old = ' && material.nearFadeEnd >= 0.0f'
           New = '' }) },
    @{ Name = "ztraceni u kamery: zacatek se nepreda z materialu"; File = $submit; Edits = @(
        @{ Old = 'drawingState.nearFadeStart = material.nearFadeStart;'
           New = '' }) },
    @{ Name = "ztraceni u kamery: konec se nepreda z materialu"; File = $submit; Edits = @(
        @{ Old = 'drawingState.nearFadeEnd = material.nearFadeEnd;'
           New = '' }) },
    @{ Name = "ztraceni u kamery: plati i na dratenem modelu"; File = $drawConstants; Edits = @(
        @{ Old = 'if (!wired && drawingState.nearFadeStart > 0.0f)'
           New = 'if (drawingState.nearFadeStart > 0.0f)' }) },
    @{ Name = "ztraceni u kamery: michany povrch ztraci pixely misto alfy"; File = $drawConstants; Edits = @(
        @{ Old = 'drawingState.blend ? -drawingState.nearFadeStart : drawingState.nearFadeStart;'
           New = 'drawingState.nearFadeStart;' }) },
    @{ Name = "ztraceni u kamery: opengl meri hloubku misto vzdalenosti"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'length(view)'
           New = '-view.z' }) },
    @{ Name = "ztraceni u kamery: opengl zbytek je obracene"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'if (amount > '
           New = 'if (1.0 - amount > ' }) },
    @{ Name = "ztraceni u kamery: opengl vzorky pixelu maji stejny prah"; File = $glslMeshFragment; Edits = @(
        @{ Old = ' + float(i) / float(samples())'
           New = '' }) },
    @{ Name = "ztraceni u kamery: opengl zahodi vysledek alfa testu"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'gl_SampleMask[0] &= fade'
           New = 'gl_SampleMask[0] = fade' }) },
    @{ Name = "ztraceni u kamery: d3d12 meri hloubku misto vzdalenosti"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'length(view)'
           New = '-view.z' }) },
    @{ Name = "ztraceni u kamery: d3d12 zbytek je obracene"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'if (amount > '
           New = 'if (1.0 - amount > ' }) },
    @{ Name = "ztraceni u kamery: d3d12 vzorky pixelu maji stejny prah"; File = $hlslMeshPixel; Edits = @(
        @{ Old = ' + float(i) / float(samples())'
           New = '' }) },
    @{ Name = "ztraceni u kamery: d3d12 zahodi vysledek alfa testu"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'coverage &= fade'
           New = 'coverage = fade' }) },
    @{ Name = "mekky okraj: zaporny projde"; File = $resourceManager; Edits = @(
        @{ Old = ' && material.softDistance >= 0.0f'
           New = '' }) },
    @{ Name = "mekky okraj: nekonecny projde"; File = $resourceManager; Edits = @(
        @{ Old = 'std::isfinite(material.softDistance) && '
           New = '' }) },
    @{ Name = "mekky okraj: nepreda se z materialu"; File = $submit; Edits = @(
        @{ Old = 'drawingState.softDistance = material.softDistance;'
           New = '' }) },
    @{ Name = "mekky okraj: plati i bez michani"; File = $drawConstants; Edits = @(
        @{ Old = 'if (drawingState.blend && !wired && drawingState.softDistance'
           New = 'if (!wired && drawingState.softDistance' }) },
    @{ Name = "mekky okraj: plati i na dratenem modelu"; File = $drawConstants; Edits = @(
        @{ Old = 'if (drawingState.blend && !wired && drawingState.softDistance'
           New = 'if (drawingState.blend && drawingState.softDistance' }) },
    @{ Name = "mekky okraj: plati i bez perspektivy"; File = $drawConstants; Edits = @(
        @{ Old = 'projection.at(3, 2) != 0.0f'
           New = 'true' }) },
    @{ Name = "mekky okraj: prvky projekce prohozene"; File = $drawConstants; Edits = @(
        @{ Old = 'projection.at(2, 2), projection.at(2, 3), 0.0f'
           New = 'projection.at(2, 3), projection.at(2, 2), 0.0f' }) },
    @{ Name = "mekky okraj: opengl obracene"; File = $glslMeshFragment; Edits = @(
        @{ Old = '(away.x - away.y) / u[34].x'
           New = '(away.y - away.x) / u[34].x' }) },
    @{ Name = "mekky okraj: opengl hloubka neni v NDC"; File = $glslMeshFragment; Edits = @(
        @{ Old = '2.0 * vec2(behind, gl_FragCoord.z) - 1.0'
           New = 'vec2(behind, gl_FragCoord.z)' }) },
    @{ Name = "mekky okraj: opengl vic vzorku cte prazdnou texturu"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'samples() > 1 ? texelFetch(sceneDepthSamples, at, 0).r : '
           New = '' }) },
    @{ Name = "mekky okraj: opengl hloubka se nenavaze"; File = $geometryGl; Edits = @(
        @{ Old = 'api.BindTextureUnit(depthUnit, depth->texture);'
           New = '' }) },
    @{ Name = "mekky okraj: opengl bez hloubky povrch zmizi"; File = $geometryGl; Edits = @(
        @{ Old = 'constants.u[kSoftRow][0] = 0.0f;'
           New = '' }) },
    @{ Name = "mekky okraj: d3d12 obracene"; File = $hlslMeshPixel; Edits = @(
        @{ Old = '(away.x - away.y) / u[34].x'
           New = '(away.y - away.x) / u[34].x' }) },
    @{ Name = "mekky okraj: d3d12 hloubka neni v NDC"; File = $hlslMeshPixel; Edits = @(
        @{ Old = '2.0 * float2(behind, position.z) - 1.0'
           New = 'float2(behind, position.z)' }) },
    @{ Name = "mekky okraj: d3d12 hloubka se nenavaze"; File = $geometryD3D12; Edits = @(
        @{ Old = 'readsDepth ? depth->sampled->index : noDepth'
           New = 'noDepth' }) },
    @{ Name = "mekky okraj: d3d12 bez hloubky povrch zmizi"; File = $geometryD3D12; Edits = @(
        @{ Old = 'constants.u[kSoftRow][0] = 0.0f;'
           New = '' }) },
    @{ Name = "mekky okraj: d3d12 prazdne misto spatneho druhu"; File = $geometryD3D12; Edits = @(
        @{ Old = 'area.samples > 1 ? ResourceViewsD3D12::kNoneSamples : ResourceViewsD3D12::kNone'
           New = 'ResourceViewsD3D12::kNone' }) },
    @{ Name = "mekky okraj: d3d12 hloubka zustane jen ke cteni"; File = $geometryD3D12; Edits = @(
        @{ Old = 'transitionD3D12(list, *depth->texture.Get(), kReadDepth, depth->drawState());'
           New = '' }) },
    @{ Name = "pruhlednost vrcholu: opengl se nepouzije"; File = $glslMeshVertex; Edits = @(
        @{ Old = 'vTint.a *= corner.opacity;'
           New = '' }) },
    @{ Name = "pruhlednost vrcholu: opengl misto nasobeni prepise"; File = $glslMeshVertex; Edits = @(
        @{ Old = 'vTint.a *= corner.opacity;'
           New = 'vTint.a = corner.opacity;' }) },
    @{ Name = "pruhlednost vrcholu: opengl vychozi nula"; File = $glslMeshGeometry; Edits = @(
        @{ Old = 'v.opacity = 1.0;'
           New = 'v.opacity = 0.0;' }) },
    @{ Name = "pruhlednost vrcholu: d3d12 se nepouzije"; File = $hlslMeshVertex; Edits = @(
        @{ Old = 'v.tint.a *= own.opacity;'
           New = '' }) },
    @{ Name = "pruhlednost vrcholu: d3d12 misto nasobeni prepise"; File = $hlslMeshVertex; Edits = @(
        @{ Old = 'v.tint.a *= own.opacity;'
           New = 'v.tint.a = own.opacity;' }) },
    @{ Name = "pruhlednost vrcholu: d3d12 vychozi nula"; File = $hlslMeshGeometry; Edits = @(
        @{ Old = 'v.opacity = 1.0;'
           New = 'v.opacity = 0.0;' }) },
    @{ Name = "relief: opengl smer nahoru prohozeny"; File = $glslMeshFragment; Edits = @(
        @{ Old = '- below * map.y'
           New = '+ below * map.y' }) },
    @{ Name = "relief: opengl zrcadlena plocha se nepozna"; File = $glslMeshFragment; Edits = @(
        @{ Old = '(dot(across, fromDown) < 0.0 ? -1.0 : 1.0)'
           New = '1.0' }) },
    @{ Name = "relief: opengl sila se nepouzije"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'map.xy *= u[1].w *'
           New = 'map.xy *=' }) },
    @{ Name = "relief: opengl osa bez delky"; File = $glslMeshFragment; Edits = @(
        @{ Old = ' / sqrt(size);'
           New = ';' }) },
    @{ Name = "relief: opengl odvracena plocha se rozsviti"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'min(clamp(dot(relief.xyz, u[1].xyz), 0.0, 1.0), max(kEdgeOn * dot(n, u[1].xyz), 0.0))'
           New = 'clamp(dot(relief.xyz, u[1].xyz), 0.0, 1.0)' }) },
    @{ Name = "relief: opengl bodove svetlo za hranou plochy"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'min(max(-dot(away, relief), 0.0), kEdgeOn * facing)'
           New = 'max(-dot(away, relief), 0.0)' }) },
    @{ Name = "relief: opengl bodove svetlo mapu necte"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'max(-dot(away, relief), 0.0)'
           New = 'max(-dot(away, n), 0.0)' }) },
    @{ Name = "relief: opengl normaly vrcholu jen v SmoothLambert"; File = $glslMeshVertex; Edits = @(
        @{ Old = 'u[1].w != 0.0 || u[33].x != 0.0) && u[4].w'
           New = 'u[33].x != 0.0) && u[4].w' }) },
    @{ Name = "relief: d3d12 smer nahoru prohozeny"; File = $hlslMeshPixel; Edits = @(
        @{ Old = '- below * map.y'
           New = '+ below * map.y' }) },
    @{ Name = "relief: d3d12 zrcadlena plocha se nepozna"; File = $hlslMeshPixel; Edits = @(
        @{ Old = '(dot(across, fromDown) < 0.0 ? -1.0 : 1.0)'
           New = '1.0' }) },
    @{ Name = "relief: d3d12 sila se nepouzije"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'map.xy *= u[1].w *'
           New = 'map.xy *=' }) },
    @{ Name = "relief: d3d12 osa bez delky"; File = $hlslMeshPixel; Edits = @(
        @{ Old = ' / sqrt(size);'
           New = ';' }) },
    @{ Name = "relief: d3d12 odvracena plocha se rozsviti"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'min(saturate(dot(relief.xyz, u[1].xyz)), max(kEdgeOn * dot(n, u[1].xyz), 0.0))'
           New = 'saturate(dot(relief.xyz, u[1].xyz))' }) },
    @{ Name = "relief: d3d12 bodove svetlo za hranou plochy"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'min(max(-dot(away, relief), 0.0), kEdgeOn * facing)'
           New = 'max(-dot(away, relief), 0.0)' }) },
    @{ Name = "relief: d3d12 bodove svetlo mapu necte"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'max(-dot(away, relief), 0.0)'
           New = 'max(-dot(away, n), 0.0)' }) },
    @{ Name = "relief: d3d12 normaly vrcholu jen v SmoothLambert"; File = $hlslMeshVertex; Edits = @(
        @{ Old = 'u[1].w != 0.0 || u[33].x != 0.0) && u[4].w'
           New = 'u[33].x != 0.0) && u[4].w' }) },
    @{ Name = "relief: vypinac nic nedela"; File = $submit; Edits = @(
        @{ Old = '(normalMaps || (material.distortion > 0.0f && material.blend)) && material.normalStrength'
           New = 'material.normalStrength' }) },
    @{ Name = "relief: streamovana mapa bez nahradni"; File = $submit; Edits = @(
        @{ Old = 'withContent(material.normalMap)'
           New = 'material.normalMap' }) },
    @{ Name = "relief: cizi mapa projde"; File = $resourceManager; Edits = @(
        @{ Old = 'const bool normalMapOk = isNoneOrValid(material.normalMap);'
           New = 'const bool normalMapOk = true;' }) },
    @{ Name = "relief: nekonecna sila projde"; File = $resourceManager; Edits = @(
        @{ Old = 'std::isfinite(material.normalStrength)'
           New = 'true' }) },
    @{ Name = "relief: vyska: okraje nenavazuji"; File = "GLibpp\src\Engine\Assets\NormalMap.h"; Edits = @(
        @{ Old = 'size_t(y % rows) * columns + x % columns'
           New = 'size_t(std::min(y, rows - 1)) * columns + std::min(x, columns - 1)' }) },
    @{ Name = "relief: vyska: svah dolu prohozeny"; File = "GLibpp\src\Engine\Assets\NormalMap.h"; Edits = @(
        @{ Old = 'normalY = -up'
           New = 'normalY = up' }) },
    @{ Name = "relief: vyska: sklon zavisi na rozliseni"; File = "GLibpp\src\Engine\Assets\NormalMap.h"; Edits = @(
        @{ Old = '-across * scale * float(columns)'
           New = '-across * scale * 16.0f' }) },
    @{ Name = "relief: nacitani: hloubka neni v klici"; File = $assetLoader; Edits = @(
        @{ Old = 'm_normalMaps[depth]'
           New = 'm_normalMaps[0.0f]' }) },
    @{ Name = "vlastni hodnoty: glmesh: nekonecno projde"; File = $glmesh; Edits = @(
        @{ Old = 'if (!std::isfinite(custom[i]))'
           New = 'if (false)' }) },
    @{ Name = "vlastni hodnoty: glmesh: pet na vrchol projde"; File = $glmesh; Edits = @(
        @{ Old = ' || header.customCount > GLibpp::Geometry::MeshData::kMaxCustom'
           New = '' }) },
    @{ Name = "vlastni hodnoty: mesh s kratkym polem je platny"; File = $mesh; Edits = @(
        @{ Old = 'custom.size() != positions.size() * customCount'
           New = 'false' }) },
    @{ Name = "vlastni hodnoty: mesh s peti na vrchol je platny"; File = $mesh; Edits = @(
        @{ Old = 'customCount > kMaxCustom || '
           New = '' }) },
    @{ Name = "vlastni hodnoty: zdvojeny vrchol je nema"; File = $meshModifier; Edits = @(
        @{ Old = 'm_msh.custom.push_back(value);'
           New = 'm_msh.custom.push_back(0.0f * value);' }) },
    @{ Name = "vlastni hodnoty: zdvojeny vrchol nema barvu"; File = $meshModifier; Edits = @(
        @{ Old = 'm_msh.colors.push_back(color);'
           New = 'm_msh.colors.push_back(0u * color);' }) },
    @{ Name = "vlastni hodnoty: update s jinym poctem je prepise"; File = $meshResidency; Edits = @(
        @{ Old = 'mesh.customCount == range->customCount && mesh.custom.size() == size_t(range->vertexCount) * range->customCount'
           New = 'range->customCount > 0' }) },
    @{ Name = "vlastni hodnoty: DIB orez je necte"; File = $geometryDib; Edits = @(
        @{ Old = "const Assets::VertexStream in{ mesh.positions, mesh.custom, mesh.customCount };`r`n                    Assets::VertexPosition cp;"
           New = "const Assets::VertexStream in{ mesh.positions, nullptr, 0 };`r`n                    Assets::VertexPosition cp;" }) },
    @{ Name = "vlastni hodnoty: dalsi usek vrcholu cte od zacatku"; File = "GLibpp\src\Engine\Assets\VertexShader.h"; Edits = @(
        @{ Old = 'custom + first * customCount'
           New = 'custom + first' }) },
    @{ Name = "vlastni hodnoty: opengl krok pevne ctyri"; File = $glslMeshGeometry; Edits = @(
        @{ Old = 'uint first = vertex * uint(count);'
           New = 'uint first = vertex * 4u;' }) },
    @{ Name = "vlastni hodnoty: opengl update je neprepise"; File = $meshGl; Edits = @(
        @{ Old = 'write(custom, mesh.custom);'
           New = '' }) },
    @{ Name = "vlastni hodnoty: ve stinu se nectou"; File = $drawConstants; Edits = @(
        @{ Old = 'u[kSpecularRow][2] = float(customCount);'
           New = '' }) },
    @{ Name = "vlastni hodnoty: d3d12 statistika cte polohy"; File = "GLibpp\src\Engine\Render\Backend\D3D12\TriangleCounterD3D12.h"; Edits = @(
        @{ Old = 'mesh.custom ? mesh.custom : mesh.positions'
           New = 'mesh.positions' }) },
    @{ Name = "statistika: opengl necha pocitadlo misto barev"; File = $geometryGl; Edits = @(
        @{ Old = 'api.BindBufferBase(gl::kShaderStorageBuffer, 5, buffers[5]);'
           New = '' }) },
    @{ Name = "vlastni hodnoty: d3d12 krok pevne ctyri"; File = $hlslMeshGeometry; Edits = @(
        @{ Old = 'customs[vertex * count + i]'
           New = 'customs[vertex * 4 + i]' }) },
    @{ Name = "vlastni hodnoty: d3d12 update je neprepise"; File = "GLibpp\src\Engine\Render\Backend\D3D12\MeshD3D12.h"; Edits = @(
        @{ Old = 'replace(device, commands, newCustom, custom, mesh.custom);'
           New = '' }) },
    @{ Name = "relief: glmesh: normaly NaN projdou"; File = $glmesh; Edits = @(
        @{ Old = 'if (!std::isfinite(normals[i]))'
           New = 'if (false)' }) },
    @{ Name = "pcss: opengl okraj nezavisi na vysce prekazky"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'min(0.5 * u[28].x * height / (blocked * scale), limit)'
           New = 'limit' }) },
    @{ Name = "pcss: opengl bodovy okraj nezavisi na vzdalenosti"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'min(0.5 * look.x * spread / (blocked * away), limit)'
           New = 'limit' }) },
    @{ Name = "pcss: opengl zrno z poloprusvitneho stinu"; File = $glslMeshFragment; Edits = @(
        @{ Old = '(ivec2(k % 3, k / 3 % 3) - texel % 3 + 4) % 3 - 1'
           New = '(k % 2)' }) },
    @{ Name = "pcss: opengl sikma plocha stini sama sebe"; File = $glslMeshFragment; Edits = @(
        @{ Old = '-4.0, 4.0) * scale'
           New = '-4.0, 4.0) * 0.0' }) },
    @{ Name = "pcss: opengl bodove cteni se drzi jedne steny"; File = $glslMeshFragment; Edits = @(
        @{ Old = '        faceOf(v, face, t, ahead);
        if (face == home)'
           New = '        faceOf(dir, face, t, ahead);
        if (face == home)' }) },
    @{ Name = "pcss: d3d12 okraj nezavisi na vysce prekazky"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'min(0.5 * u[28].x * height / (blocked * scale), limit)'
           New = 'limit' }) },
    @{ Name = "pcss: d3d12 bodovy okraj nezavisi na vzdalenosti"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'min(0.5 * look.x * spread / (blocked * away), limit)'
           New = 'limit' }) },
    @{ Name = "pcss: d3d12 zrno z poloprusvitneho stinu"; File = $hlslMeshPixel; Edits = @(
        @{ Old = '(int2(k % 3, k / 3 % 3) - texel % 3 + 4) % 3 - 1'
           New = '(k % 2)' }) },
    @{ Name = "pcss: d3d12 sikma plocha stini sama sebe"; File = $hlslMeshPixel; Edits = @(
        @{ Old = '-4.0, 4.0) * scale'
           New = '-4.0, 4.0) * 0.0' }) },
    @{ Name = "pcss: d3d12 bodove cteni se drzi jedne steny"; File = $hlslMeshPixel; Edits = @(
        @{ Old = '        faceOf(v, face, t, ahead);
        if (face == home)'
           New = '        faceOf(dir, face, t, ahead);
        if (face == home)' }) },
    @{ Name = "pcss: pasmo bez mista na mekky okraj"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = '(r + s.softReach()) /'
           New = 'r /' }) },
    @{ Name = "stiny: jedine pasmo jen v ctvrtine mapy"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 's.count == 1 ? mapSize : mapSize / 2'
           New = 'mapSize / 2' }) },
    @{ Name = "stiny: rezerva bez odsazeni po normale"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = ' + kNormalTexels * std::fmin(settings.bias, ShadowSettings::kMaxBias);'
           New = ';' }) },
    @{ Name = "stiny: neplatne nastaveni projde"; File = "GLibpp\src\Engine\Render\ShadowMap.h"; Edits = @(
        @{ Old = 'if (mapSize < kMinSize || !settings.valid())'
           New = 'if (mapSize < kMinSize)' }) },
    @{ Name = "pcss: pocet cteni se nedostane na kartu"; File = "GLibpp\src\Engine\Render\Backend\Common\DrawConstants.h"; Edits = @(
        @{ Old = 'float(drawingState.softShadowSamples)'
           New = '0.0f' }) },
    @{ Name = "pcss: svetlo bez softLimit zustane mekke"; File = "GLibpp\src\Engine\Render\DrawListSubmit.h"; Edits = @(
        @{ Old = 'light.softLimit > 0.0f ? light.size : 0.0f'
           New = 'light.size' }) },
    @{ Name = "pcss: odsazeni bodoveho stinu bez stropu"; File = "GLibpp\src\Engine\Render\DrawListSubmit.h"; Edits = @(
        @{ Old = 'std::fmin(light.shadowBias, ShadowSettings::kMaxBias)'
           New = 'light.shadowBias' }) },
    @{ Name = "pcss: neplatna podoba bodoveho stinu projde"; File = "GLibpp\src\Engine\Render\PointLight.h"; Edits = @(
        @{ Old = '&& shadowBias >= 0.0f && std::isfinite(shadowBias) &&'
           New = '&&' }) },
    @{ Name = "pcss: smycka pocet cteni nepreda"; File = $renderer; Edits = @(
        @{ Old = 'settings.pointShadowTile, settings.softShadowSamples, settings.interpolationDelay, settings.overlayQuads,'
           New = 'settings.pointShadowTile, 18, settings.interpolationDelay, settings.overlayQuads,' }) },
    @{ Name = "rub: d3d12 plne ho kresli"; File = $geometryD3D12; Edits = @(
        @{ Old = 'make({ .depth = true, .cull = cull })'
           New = 'make({ .depth = true })' }) },
    @{ Name = "vyhlazovani: smycka pocet vzorku z nastaveni nepreda"; File = $renderer; Edits = @(
        @{ Old = 'width, height, settings.samples, settings.shadowMapSize,'
           New = 'width, height, 1, settings.shadowMapSize,' }) },
    @{ Name = "vyhlazovani: krok snimku pocet vzorku nepreda"; File = $framePipeline; Edits = @(
        @{ Old = 'color.samples = depth.samples = samples;'
           New = '' }) },

    @{ Name = "alfa test: rasterizer DIB se pokryti nezepta"; File = $rasterizer; Edits = @(
        @{ Old = 'else if (z < depthRow[x] && Shader::covers(pxIn, uniforms))'
           New = 'else if (z < depthRow[x])' }) },

    @{ Name = "alfa test: DIB vybere tabulku bez alfa testu"; File = $rasterizer; Edits = @(
        @{ Old = '            if (alphaTest)
            {
                return fogged ? dispatch<FoggedAlphaTested>(id) : dispatch<AlphaTested>(id);
            }'
           New = '' }) },

    @{ Name = "alfa test: prah obracene"; File = $alphaTested; Edits = @(
        @{ Old = 'return (level0[size_t(y) * uni.textureWidth + x] >> 24) >= uni.alphaTestLevel;'
           New = 'return (level0[size_t(y) * uni.textureWidth + x] >> 24) < uni.alphaTestLevel;' }) },

    @{ Name = "alfa test: zahozeny pixel zapise hloubku"; File = $rasterizer; Edits = @(
        @{ Old = 'else if (z < depthRow[x] && Shader::covers(pxIn, uniforms))'
           New = 'else if (z < depthRow[x] && ((depthRow[x] = z), Shader::covers(pxIn, uniforms)))' }) },

    @{ Name = "alfa test: s mlhou se alfa test ztrati"; File = $rasterizer; Edits = @(
        @{ Old = 'return fogged ? dispatch<FoggedAlphaTested>(id) : dispatch<AlphaTested>(id);'
           New = 'return fogged ? dispatch<Fogged>(id) : dispatch<AlphaTested>(id);' }) },

    @{ Name = "alfa test: s alfa testem se mlha ztrati"; File = $rasterizer; Edits = @(
        @{ Old = 'return fogged ? dispatch<FoggedAlphaTested>(id) : dispatch<AlphaTested>(id);'
           New = 'return fogged ? dispatch<AlphaTested>(id) : dispatch<AlphaTested>(id);' }) },

    @{ Name = "alfa test: bez textury se nekresli nic"; File = $alphaTested; Edits = @(
        @{ Old = '            return true;'
           New = '            return false;' }) },

    @{ Name = "backend: plocha normala ma obracenou slozku Z"; File = $vertexNormal; Edits = @(
        @{ Old = 'abX * acY - abY * acX };'
           New = 'abY * acX - abX * acY };' }) },

    @{ Name = "backend: normala z promitnutych souradnic misto z view space"; File = $geometryDib; Edits = @(
        @{ Old = '*view++ = out.viewX;'
           New = '*view++ = out.clipX;' },
        @{ Old = '*view++ = out.viewY;'
           New = '*view++ = out.clipY;' },
        @{ Old = '*view++ = out.viewZ;'
           New = '*view++ = out.clipZ;' }) },

    @{ Name = "backend: obraz vzhuru nohama (osa Y obrazovky neotocena)"; File = $projectVertex; Edits = @(
        @{ Old = '(-(y / w) * 0.5f'
           New = '(y / w * 0.5f' }) },

    @{ Name = "backend: viewport bez vodorovneho posunu"; File = $projectVertex; Edits = @(
        @{ Old = '* area.width + area.x'
           New = '* area.width' }) },

    @{ Name = "backend: viewport bez svisleho posunu"; File = $projectVertex; Edits = @(
        @{ Old = '* area.height + area.y'
           New = '* area.height' }) },

    @{ Name = "backend: osy ignoruji posun viewportu"; File = $projectAxes; Edits = @(
        @{ Old = 'const ScreenArea area = screenArea(drawingState.getViewport());'
           New = 'ScreenArea area = screenArea(drawingState.getViewport()); area.x = area.y = 0.0f;' }) },

    @{ Name = "backend: normala jen z modelove matice, bez view"; File = $geometryDib; Edits = @(
        @{ Old = 'const Mtx4 mv = drawingState.getModelView(transform);'
           New = 'const Mtx4 mv = transform;' }) },

    # near rovina podle konvence D3D (z >= 0) misto GL (z >= -w): rez se posune dal od kamery
    @{ Name = "backend: orez near rovinou podle jine konvence (z >= 0)"; File = $clip; Edits = @(
        @{ Old = 'case kClipPlaneNear:   return p.z + p.w;'
           New = 'case kClipPlaneNear:   return p.z;' }) },

    @{ Name = "backend: clear nemaze hloubku"; File = $backendDib; Edits = @(
        @{ Old = 'depth->depthbuffer.size(), std::bit_cast<uint32_t>(kDepthFar));'
           New = '0, std::bit_cast<uint32_t>(kDepthFar));' }) },

    @{ Name = "backend: trojuhelnik pres near rovinu se neorizne a zmizi"; File = $geometryDib; Edits = @(
        @{ Old = 'const uint32_t polyCount = clipTriangle(clipIn, poly);'
           New = 'const uint32_t polyCount = 0;' }) },

    @{ Name = "backend: vrchol vznikly orezem bez perspektivni korekce"; File = $geometryDib; Edits = @(
        @{ Old = 'siw[k] = v.invW;'
           New = 'siw[k] = 1.0f;' }) },

    @{ Name = "backend: vrcholova faze bez 1/w (UV bez perspektivni korekce)"; File = $geometryDib; Edits = @(
        @{ Old = 'invW[vi] = v.invW;'
           New = 'invW[vi] = v.invW > 0.0f ? 1.0f : 0.0f;' }) },

    @{ Name = "backend: UV se ctou od spatneho mista v poli backendu"; File = $residencyDib; Edits = @(
        @{ Old = 'meshes.uvs().data() + size_t(range->vertexOffset) * 2;'
           New = 'meshes.uvs().data() + size_t(range->vertexOffset);' }) },

    @{ Name = "backend: pozice vsech meshu se ctou od zacatku pole backendu"; File = $residencyDib; Edits = @(
        @{ Old = 'meshes.positions().data() + range->vertexOffset;'
           New = 'meshes.positions().data();' }) },

    @{ Name = "statistika: vykreslene se pocitaji pred orezem frustumem"; File = $geometryDib; Edits = @(
        @{ Old = '++counts.submitted;'
           New = '++counts.submitted;
                ++counts.drawn;' },
        @{ Old = '                {
                    ++counts.drawn;
                }'
           New = '                    ;' }) },

    @{ Name = "statistika: vykreslene se nepocitaji vubec"; File = $geometryDib; Edits = @(
        @{ Old = '                {
                    ++counts.drawn;
                }'
           New = '                    ;' }) },

    @{ Name = "statistika: take pocitadla nevynuluje"; File = $backendDib; Edits = @(
        @{ Old = '            frameStats = {};'
           New = '' }) },

    @{ Name = "statistika: pocita se i vypnuta"; File = $backendDib; Edits = @(
        @{ Old = '            if (frameStatsOn)'
           New = '            if (true)' }) },

    @{ Name = "statistika: odeslane se pocitaji az po orezu frustumem"; File = $geometryDib; Edits = @(
        @{ Old = '                ++counts.submitted;
'
           New = '' },
        @{ Old = 'if (!wiredFlag || (ocA | ocB | ocC) == 0)'
           New = '++counts.submitted; if (!wiredFlag || (ocA | ocB | ocC) == 0)' }) },

    @{ Name = "statistika: drat pres okraj jehlanu se pocita"; File = $geometryDib; Edits = @(
        @{ Old = 'if (!wiredFlag || (ocA | ocB | ocC) == 0)'
           New = 'if (true)' }) },

    @{ Name = "statistika: prepnuti nezahodi nevyzvednuta cisla"; File = $guardedBackend; Edits = @(
        @{ Old = '            backend.frameStatsEnable(on);'
           New = '' }) },
    @{ Name = "backend: statistika se zapina i beze zmeny"; File = $guardedBackend; Edits = @(
        @{ Old = '            if (on == frameStatsOn)
            {
                return;
            }'
           New = '' }) },
    @{ Name = "backend: koncept nechce drawMesh"; File = $renderBackend; Edits = @(
        @{ Old = '            { b.drawMesh(drawingState, mesh, transform, color, flag) } -> std::same_as<void>;'
           New = '' }) },
    @{ Name = "backend: koncept dovoli hazejici clear"; File = $renderBackend; Edits = @(
        @{ Old = '{ b.clear(drawingState) } noexcept'
           New = '{ b.clear(drawingState) }' }) },
    @{ Name = "backend: koncept nehlida textureEvict"; File = $renderBackend; Edits = @(
        @{ Old = '            { b.textureEvict(texture, retired) } noexcept -> std::same_as<void>;'
           New = '' }) },
    @{ Name = "backend: koncept nehlida zapojeni nahrane textury"; File = $renderBackend; Edits = @(
        @{ Old = '        && UploaderComplete<B>'
           New = '' }) },
    @{ Name = "backend: koncept dovoli jmeno za behu"; File = $renderBackend; Edits = @(
        @{ Old = ' typename std::bool_constant<(B::kBackendName != nullptr)>;'
           New = '' }) },
    @{ Name = "backend: obal nahravac backendu neprevezme"; File = $guardedBackend; Edits = @(
        @{ Old = 'class GuardedBackend : public internal::UploaderOfBackend<Backend>'
           New = 'class GuardedBackend' }) },
    @{ Name = "backend: vychozi streamovani predstira uspech"; File = $backendDefaults; Edits = @(
        @{ Old = 'bool textureStream(Assets::TextureHandle, PreparedTexture&&, PreparedTexture*)
        {
            return false;
        }'
           New = 'bool textureStream(Assets::TextureHandle, PreparedTexture&&, PreparedTexture*)
        {
            return true;
        }' }) },

    @{ Name = "backend: vyslovna CUDA bez CUDA tise prejde na DIB"; File = $backendChoice; Edits = @(
        @{ Old = 'return detail::refusedBackend(BackendKind::CUDA,
                "pozadovany'
           New = 'return detail::requestedBackend(BackendKind::DIB,
                "pozadovany' }) },

    @{ Name = "backend: auto se neoznaci jako automaticky"; File = $backendChoice; Edits = @(
        @{ Old = 'return detail::automaticBackend(BackendKind::DIB,'
           New = 'return detail::requestedBackend(BackendKind::DIB,' }) },

    @{ Name = "backend: CUDA bez zarizeni se povazuje za dostupnou"; File = $backendChoice; Edits = @(
        @{ Old = 'const bool cudaUsable = available.cudaCompiled && available.cudaDevice;'
           New = 'const bool cudaUsable = available.cudaCompiled;' }) },

    @{ Name = "backend: hodnota jen malymi pismeny"; File = $backendChoice; Edits = @(
        @{ Old = 'c = char(c - ''A'' + ''a'');'
           New = '' }) },

    @{ Name = "backend: auto vybere DIB, i kdyz je CUDA dostupna"; File = $backendChoice; Edits = @(
        @{ Old = '            if (cudaUsable)
            {
                return detail::automaticBackend(BackendKind::CUDA, "auto: CUDA je prelozena i dostupna");
            }'
           New = '' }) },

    @{ Name = "backend: neplatna hodnota v ini tise plati jako auto"; File = $appConfig; Edits = @(
        @{ Old = '                backendInvalid = std::string(val);'
           New = '' }) },

    @{ Name = "backend: --backend neplatnou hodnotu z ini neprebije"; File = $appConfig; Edits = @(
        @{ Old = '            if (arguments.name() == "--backend")
            {
                backendInvalid.clear();
            }'
           New = '' }) },

    # ---- prezenter: volba pri startu, prepinace, konfigurace dema (Present-2) ----
    @{ Name = "prezenter: vyslovne D3D11 bez D3D11 tise prejde na GDI"; File = $presenterChoice; Edits = @(
        @{ Old = 'return detail::refusedPresenter(PresenterKind::D3D11,
                "pozadovany'
           New = 'return detail::requestedPresenter(PresenterKind::GDI,
                "pozadovany' }) },

    @{ Name = "prezenter: auto se neoznaci jako automaticky"; File = $presenterChoice; Edits = @(
        @{ Old = 'return detail::automaticPresenter(PresenterKind::GDI,'
           New = 'return detail::requestedPresenter(PresenterKind::GDI,' }) },

    @{ Name = "prezenter: auto vybere GDI, i kdyz je D3D11 dostupne"; File = $presenterChoice; Edits = @(
        @{ Old = '            if (available.d3d11)
            {
                return detail::automaticPresenter(PresenterKind::D3D11, "auto: D3D11 je dostupne");
            }'
           New = '' }) },

    @{ Name = "prezenter: D3D12 projde s kazdym backendem"; File = $presenterChoice; Edits = @(
        @{ Old = 'if (backend != BackendKind::D3D12 && request == PresenterRequest::D3D12)'
           New = 'if (false)' }) },
    @{ Name = "prezenter: backend D3D12 dostane D3D11"; File = $presenterChoice; Edits = @(
        @{ Old = 'if (backend == BackendKind::D3D12 && request == PresenterRequest::Auto)'
           New = 'if (false)' }) },
    @{ Name = "prezenter: D3D11 s backendem D3D12 projde"; File = $presenterChoice; Edits = @(
        @{ Old = 'if (backend == BackendKind::D3D12 && request == PresenterRequest::D3D11)'
           New = 'if (false)' }) },
    @{ Name = "d3d12: snimek na karte se vyda i pro texturu"; File = $backendD3D12; Edits = @(
        @{ Old = 'if (!color || color->isDepth() || color->isShaderResource())'
           New = 'if (!color || color->isDepth())' }) },
    @{ Name = "d3d12: snimek na karte se nepreda karte"; File = $backendD3D12; Edits = @(
        @{ Old = 'if (const HRESULT result = submitAndWait(); FAILED(result)) [[unlikely]]'
           New = 'if (const HRESULT result = S_OK; FAILED(result)) [[unlikely]]' }) },

    @{ Name = "prezenter: hodnota jen malymi pismeny"; File = $presenterChoice; Edits = @(
        @{ Old = 'c = char(c - ''A'' + ''a'');'
           New = '' }) },

    @{ Name = "prezenter: jmeno nesouhlasi s Presenter::kName"; File = $presenterChoice; Edits = @(
        @{ Old = 'case PresenterKind::D3D11: return "D3D11";'
           New = 'case PresenterKind::D3D11: return "DX11";' }) },

    @{ Name = "prepinace: --present prezenter nezapise"; File = $hostOptions; Edits = @(
        @{ Old = '            settings.presenter = *parsed;'
           New = '            (void)parsed;' }) },

    @{ Name = "prepinace: cizi prepinac se cte jako --backend"; File = $hostOptions; Edits = @(
        @{ Old = 'if (name == "--backend")'
           New = 'if (name != "--present")' }) },

    @{ Name = "present: neplatna hodnota v ini tise plati jako auto"; File = $appConfig; Edits = @(
        @{ Old = '                presentInvalid = std::string(val);'
           New = '' }) },

    @{ Name = "present: --present neplatnou hodnotu z ini neprebije"; File = $appConfig; Edits = @(
        @{ Old = '            if (arguments.name() == "--present")
            {
                presentInvalid.clear();
            }'
           New = '' }) },

    # ---- cekani na obrazovku v prezenterech Direct3D (PresentPacing) ----
    @{ Name = "present: pocet obnoveni se nezapamatuje"; File = $presentPacing; Edits = @(
        @{ Old = '            wanted = count;'
           New = '            (void)count;' }) },

    @{ Name = "present: vic obnoveni, nez Present umi, se mu preda"; File = $presentPacing; Edits = @(
        @{ Old = 'return wanted <= kMaxSyncInterval ? wanted : 0u;'
           New = 'return wanted;' }) },

    @{ Name = "present: nejvyssi dovoleny pocet obnoveni se nepouzije"; File = $presentPacing; Edits = @(
        @{ Old = 'return wanted <= kMaxSyncInterval ? wanted : 0u;'
           New = 'return wanted < kMaxSyncInterval ? wanted : 0u;' }) },

    @{ Name = "present: s vsync se obraz smi trhat"; File = $presentPacing; Edits = @(
        @{ Old = 'return wanted == 0;'
           New = 'return syncInterval() == 0;' }) },

    @{ Name = "present: cekani z minuleho snimku plati dal"; File = $presentPacing; Edits = @(
        @{ Old = '            waitedInShow = false;'
           New = '' }) },

    @{ Name = "present: druhy obraz snimku zapomene cekani prvniho"; File = $presentPacing; Edits = @(
        @{ Old = 'waitedInShow = waitedInShow || waited;'
           New = 'waitedInShow = waited;' }) },

    @{ Name = "present: titulek bez jmena prezenteru"; File = $renderer; Edits = @(
        @{ Old = '(presenterLabel.empty() ? std::string() : " \u00b7 " + std::string(presenterLabel))'
           New = 'std::string()' }) },

    @{ Name = "statistika: titulek bez oddelovace tisicu"; File = $renderer; Edits = @(
        @{ Old = 'out[o++] = '' '';'
           New = '' }) },

    @{ Name = "statistika: titulek prohodi vykreslene a odeslane"; File = $renderer; Edits = @(
        @{ Old = 'std::snprintf(t.text, sizeof(t.text), "Tri: %s / %s", drawn, submitted);'
           New = 'std::snprintf(t.text, sizeof(t.text), "Tri: %s / %s", submitted, drawn);' }) },

    @{ Name = "backend: zastaraly handle meshe nebo textury se najde"; File = $handleMap; Edits = @(
        @{ Old = 'return h.index < rows.size() && rows[h.index].used
                && rows[h.index].generation == h.generation;'
           New = 'return h.index < rows.size() && rows[h.index].used;' }) },
    @{ Name = "tabulka handlu: jen rezervovany radek se najde"; File = $handleMap; Edits = @(
        @{ Old = 'return h.index < rows.size() && rows[h.index].used
                && rows[h.index].generation == h.generation;'
           New = 'return h.index < rows.size() && rows[h.index].generation == h.generation;' }) },
    @{ Name = "geometrie meshu: offset indexu podle vrcholu"; File = $meshResidency; Edits = @(
        @{ Old = 'range.indexOffset = static_cast<uint32_t>(indexData.size());'
           New = 'range.indexOffset = static_cast<uint32_t>(positionData.size());' }) },
    @{ Name = "tabulka handlu: odpojeny radek se dal najde"; File = $handleMap; Edits = @(
        @{ Old = '            if (owns(h))
            {
                rows[h.index].used = false;
            }'
           New = '' }) },
    @{ Name = "tabulka handlu: erase nehlida vlastnika radku"; File = $handleMap; Edits = @(
        @{ Old = 'if (owns(h))'
           New = 'if (h.index < rows.size())' }) },
    @{ Name = "tabulka handlu: put necha generaci stareho vlastnika"; File = $handleMap; Edits = @(
        @{ Old = 'row.generation = h.generation;'
           New = 'if (!row.used) row.generation = h.generation;' }) },
    @{ Name = "tabulka handlu: forEach projde i odpojene radky"; File = $handleMap; Edits = @(
        @{ Old = 'if (row.used)
                {
                    f(row.value);
                }'
           New = 'f(row.value);' }) },
    @{ Name = "geometrie meshu: mesh bez UV nedostane nuly"; File = $meshResidency; Edits = @(
        @{ Old = '            {
                uvData.insert(uvData.end(), mesh.positions.size() * 2, 0.0f);
            }'
           New = '                {}' }) },
    @{ Name = "geometrie meshu: meshUpdate neprenese UV"; File = $meshResidency; Edits = @(
        @{ Old = '            {
                std::copy(mesh.uvs.begin(), mesh.uvs.end(), uvData.begin() + size_t(range->vertexOffset) * 2);
            }'
           New = '                {}' }) },

    @{ Name = "backend: osy maji prohozene barvy X a Y"; File = $projectAxes; Edits = @(
        @{ Old = '{ 0xFFFF0000, 0xFF00FF00, 0xFF0000FF }'
           New = '{ 0xFF00FF00, 0xFFFF0000, 0xFF0000FF }' }) },

    @{ Name = "osy: osa za okem se nakresli"; File = $projectAxes; Edits = @(
        @{ Old = '        if (ra < 0.0f && rb < 0.0f)
        {
            return false;
        }'
           New = '' }) },
    @{ Name = "osy: orizne se spatny konec"; File = $projectAxes; Edits = @(
        @{ Old = 'A = P;'
           New = 'B = P;' },
        @{ Old = 'else
        {
            B = P;
        }'
           New = 'else
        {
            A = P;
        }' }) },
    @{ Name = "projekce: vrchol za okem se promitne"; File = $projectVertex; Edits = @(
        @{ Old = 'if (!clipProjectable(v.clipZ, v.clipW))'
           New = 'if (false)' }) },
    @{ Name = "projekce: vrchol mimo jehlan se nepromitne"; File = $projectVertex; Edits = @(
        @{ Old = 'if (!clipProjectable(v.clipZ, v.clipW))'
           New = 'if (outcode != 0)' }) },
    @{ Name = "projekce: hloubka se nedeli w"; File = $projectVertex; Edits = @(
        @{ Old = 'z / w, 1.0f / w };'
           New = 'z, 1.0f / w };' }) },
    @{ Name = "plocha normala: zdegenerovany trojuhelnik deli nulou"; File = $vertexNormal; Edits = @(
        @{ Old = 'if (length > 0.00001f)'
           New = 'if (true)' }) },
    @{ Name = "plocha normala: delka se nesrovna"; File = $vertexNormal; Edits = @(
        @{ Old = 'if (length > 0.00001f)'
           New = 'if (false)' }) },
    @{ Name = "backend: kopie barvy obracenym smerem"; File = $backendDib; Edits = @(
        @{ Old = 'std::memcpy(dst->framebuffer, src->framebuffer, src->pixelCount() * sizeof(uint32_t));'
           New = 'std::memcpy(src->framebuffer, dst->framebuffer, src->pixelCount() * sizeof(uint32_t));' }) },

    @{ Name = "backend: davka kresli vsechny instance na miste prvni"; File = $backendDefaults; Edits = @(
        @{ Old = 'drawingState, h, items[i].transform, items[i].color, wired);'
           New = 'drawingState, h, items[0].transform, items[i].color, wired);' }) },

    @{ Name = "mailbox: consume schranku nevyprazdni"; File = $mailbox; Edits = @(
        @{ Old = 'uint64_t bits = slot.exchange(0, std::memory_order_acquire);'
           New = 'uint64_t bits = slot.load(std::memory_order_acquire);' }) },

    @{ Name = "mailbox: vyhrava prvni zapis misto posledniho"; File = $mailbox; Edits = @(
        @{ Old = 'slot.store(std::bit_cast<uint64_t>(value), std::memory_order_release);'
           New = 'uint64_t empty = 0; slot.compare_exchange_strong(empty, std::bit_cast<uint64_t>(value));' }) },

    @{ Name = "RunState: stop() neni konecny"; File = $runState; Edits = @(
        @{ Old = 'm_state.store(Stopped, std::memory_order_release);'
           New = 'm_state.store(NotStarted, std::memory_order_release);' }) },

    @{ Name = "RunState: start() prepise stav bez ohledu na stop()"; File = $runState; Edits = @(
        @{ Old = 'm_state.compare_exchange_strong(expected, Running,
            std::memory_order_acq_rel, std::memory_order_acquire);'
           New = 'm_state.store(Running, std::memory_order_release); (void)expected;' }) },

    @{ Name = "handle: vychozi handle miri na slot 0"; File = $handle; Edits = @(
        @{ Old = 'uint32_t index = std::numeric_limits<uint32_t>::max();'
           New = 'uint32_t index = 0;' }) },

    @{ Name = "handle: rovnost neporovnava generaci"; File = $handle; Edits = @(
        @{ Old = 'friend constexpr bool operator==(const Handle&, const Handle&) = default;'
           New = 'friend constexpr bool operator==(const Handle& a, const Handle& b) { return a.index == b.index; }' }) },

    @{ Name = "registr: remove() nezvysi generaci"; File = $registry; Edits = @(
        @{ Old = 'slots[h.index].generation++;'
           New = ';' }) },

    @{ Name = "registr: isValid() neporovnava generaci"; File = $registry; Edits = @(
        @{ Old = 'return slot.item != nullptr && slot.generation == h.generation;'
           New = 'return slot.item != nullptr;' }) },

    @{ Name = "registr: forEach predava handle se spatnou generaci"; File = $registry; Edits = @(
        @{ Old = 'f(Handle{ i, slots[i].generation }, *slots[i].item);'
           New = 'f(Handle{ i, 0 }, *slots[i].item);' }) },

    @{ Name = "registr: reset() znici stary objekt driv, nez vytvori novy"; File = $registry; Edits = @(
        @{ Old = '{
        assert(isValid(h));

        // Nový objekt se vytvoří DŘÍV, než se starý zahodí: když jeho konstruktor'
           New = '{
        assert(isValid(h));
        slots[h.index].item.reset();

        // Nový objekt se vytvoří DŘÍV, než se starý zahodí: když jeho konstruktor' }) },

    # puvodni chyba doslova: slot se z freeListu odebere a objekt se konstruuje
    # az potom - pri vyjimce z konstruktoru je slot ztraceny
    @{ Name = "registr: add() odebere volny slot a teprve pak konstruuje"; File = $registry; Edits = @(
        @{ Old = 'auto fresh = std::make_unique<T>(std::forward<Args>(args)...);

        uint32_t index;'
           New = 'uint32_t index;' },
        @{ Old = 'slots[index].item = std::move(fresh);'
           New = 'slots[index].item = std::make_unique<T>(std::forward<Args>(args)...);' },
        @{ Old = 'slots.push_back(Slot{ std::move(fresh), 0 });'
           New = 'slots.push_back(Slot{ std::make_unique<T>(std::forward<Args>(args)...), 0 });' }) },

    @{ Name = "snimek: novy stav od logiky se neprijme"; File = $framePipeline; Edits = @(
        @{ Old = 'if (logicStates.update_reader())'
           New = 'if (false)' }) },

    @{ Name = "snimek: historie se posouva i bez noveho stavu"; File = $framePipeline; Edits = @(
        @{ Old = 'if (logicStates.update_reader())'
           New = 'logicStates.update_reader();' }) },

    @{ Name = "snimek: rezerva interpolace se pricita misto odecita"; File = $framePipeline; Edits = @(
        @{ Old = 'now - visualDelay'
           New = 'now + visualDelay' }) },

    @{ Name = "snimek: rezerva interpolace se neuplatni"; File = $framePipeline; Edits = @(
        @{ Old = 'const double visualTime = now - visualDelay;'
           New = 'const double visualTime = now;' }) },

    @{ Name = "snimek: prohozeny starsi a novejsi stav"; File = $framePipeline; Edits = @(
        @{ Old = 'interpolateState(older.state, newer.state, static_cast<float>(pick.alpha))'
           New = 'interpolateState(newer.state, older.state, static_cast<float>(pick.alpha))' }) },

    @{ Name = "snimek: do Slerp jde neorezana alfa"; File = $framePipeline; Edits = @(
        @{ Old = 'stateInterpolated = interpolateState(older.state, newer.state, static_cast<float>(pick.alpha));'
           New = 'stateInterpolated = interpolateState(older.state, newer.state, static_cast<float>(pick.alphaRaw));' }) },

    @{ Name = "snimek: zmena velikosti hloubkoveho targetu pres handle barevneho"; File = $framePipeline; Edits = @(
        @{ Old = 'backend.targetResize(depthbufferHandle, width, height)'
           New = 'backend.targetResize(framebufferHandle, width, height)' }) },

    @{ Name = "snimek: bez stavu se nic nenakresli"; File = $framePipeline; Edits = @(
        @{ Old = 'auto drawingState = backend.createDrawingState();'
           New = 'if (history.size() == 0) return info; auto drawingState = backend.createDrawingState();' }) },

    @{ Name = "snimek: krok hlasi orezanou alfu"; File = $framePipeline; Edits = @(
        @{ Old = 'info.alphaRaw = pick.alphaRaw;'
           New = 'info.alphaRaw = pick.alpha;' }) },

    @{ Name = "snimek: poradi kroku neroste"; File = $framePipeline; Edits = @(
        @{ Old = 'info.frameIndex = ++frameIndex;'
           New = 'info.frameIndex = frameIndex;' }) },

    @{ Name = "snimek: draw list ma pevnou kapacitu, hra ji neurci"; File = $framePipeline; Edits = @(
        @{ Old = 'DrawStorage::createAtStart(drawListCapacityOf(game, stateInterpolated, drawCommands))'
           New = 'DrawStorage::createAtStart(16)' }) },

    @{ Name = "snimek: na kapacitu se pta znovu kazdy snimek"; File = $framePipeline; Edits = @(
        @{ Old = 'drawList.reset();'
           New = 'drawList.reset(); (void)drawListCapacityOf(game, *drawn, 16);' }) },

    @{ Name = "snimek: draw list se mezi snimky nemaze"; File = $framePipeline; Edits = @(
        @{ Old = 'drawList.reset();'
           New = '' }) },

    @{ Name = "snimek: meshe se do backendu nenahraji"; File = $framePipeline; Edits = @(
        @{ Old = '                backend.meshRegister(h, m);'
           New = '' }) },

    @{ Name = "snimek: textury se do backendu nenahraji"; File = $framePipeline; Edits = @(
        @{ Old = 'resources.textureForEach([&](Assets::TextureHandle h, const Assets::TextureData& t) { backend.textureRegister(h, t); });'
           New = '' }) },

    @{ Name = "snimek: prehrani dostane prazdnou arenu davek"; File = $framePipeline; Edits = @(
        @{ Old = 'storage->arena.get(), drawList.capacity(), submitState'
           New = 'storage->arena.get(), 0, submitState' }) },

    @{ Name = "snimek: arena davek je mensi nez draw list"; File = $framePipeline; Edits = @(
        @{ Old = 'storage->arena.get(), drawList.capacity(), submitState'
           New = 'storage->arena.get(), drawList.capacity() / 2, submitState' }) },

    @{ Name = "snimek: zmena velikosti nezmeni viewport"; File = $framePipeline; Edits = @(
        @{ Old = 'viewport.resize(width, height);'
           New = '' }) },

    @{ Name = "snimek: stejny rozmer stavi targety znovu"; File = $framePipeline; Edits = @(
        @{ Old = '            if (!needsResize(width, height))
            {
                return true;
            }'
           New = '' }) },

    @{ Name = "backend: DIB target pri zvetseni nema rezervu"; File = $targetDib; Edits = @(
        @{ Old = 'std::max(count, data.capacity() + data.capacity() / 2)'
           New = 'count' }) },

    @{ Name = "backend: DIB target uvolni starou pamet driv, nez ma novou"; File = $targetDib; Edits = @(
        @{ Old = 'std::vector<T> bigger;'
           New = 'std::vector<T> bigger; std::vector<T>().swap(data);' }) },

    @{ Name = "backend: DIB target bez pameti na rezervu to vzda"; File = $targetDib; Edits = @(
        @{ Old = 'bigger.reserve(count);'
           New = 'throw;' }) },

    @{ Name = "backend: DIB target po zvetseni kresli do stare pameti"; File = $targetDib; Edits = @(
        @{ Old = 'framebuffer = pixels.data();'
           New = 'if (!framebuffer) framebuffer = pixels.data();' }) },

    @{ Name = "backend: DIB target pri kazde zmene rozmeru alokuje"; File = $targetDib; Edits = @(
        @{ Old = '{
            if (count > data.capacity())'
           New = '{' }) },

    @{ Name = "backend: DIB target po zmene rozmeru drzi stary obsah"; File = $targetDib; Edits = @(
        @{ Old = 'data.assign(count, value);'
           New = 'data.resize(count, value);' }) },

    @{ Name = "backend: DIB target zmeni popis driv, nez ma pamet"; File = $targetDib; Edits = @(
        @{ Old = 'const size_t count = size_t(width) * height;'
           New = 'const size_t count = size_t(width) * height; descriptor.width = width; descriptor.height = height;' }) },

    @{ Name = "snimek: stejny rozmer se pozna jen podle barvy"; File = $framePipeline; Edits = @(
        @{ Old = '!(hasSize(framebufferHandle, width, height) && hasSize(depthbufferHandle, width, height));'
           New = '!hasSize(framebufferHandle, width, height);' }) },

    @{ Name = "snimek: stejny rozmer zakryje target bez pameti"; File = $framePipeline; Edits = @(
        @{ Old = 'return t.isUsable() && t.descriptor.width == width'
           New = 'return t.descriptor.width == width' }) },

    @{ Name = "snimek: zmena velikosti vynecha hloubkovy target"; File = $framePipeline; Edits = @(
        @{ Old = 'const bool depthOk = backend.targetResize(depthbufferHandle, width, height) != TARGET_INVALID;'
           New = 'const bool depthOk = true;' }) },

    # "nulovy rozmer se neignoruje" vypadla s Chyba-3: nulu odmitne i backend,
    # takze bez kontroly ve FramePipeline je vysledek stejny (false, nic se
    # nezmeni) - mutace by nebyla chybou

    @{ Name = "hra a logika: setup se nevyzaduje"; File = $gameLogic; Edits = @(
        @{ Old = '{ game.setup(context, state) } -> std::same_as<void>;'
           New = '' }) },

    @{ Name = "hra a logika: update se nevyzaduje"; File = $gameLogic; Edits = @(
        @{ Old = '{ constGame.update(state, step) } -> std::same_as<void>;'
           New = '' }) },

    @{ Name = "hra a logika: update nemusi byt konstantni"; File = $gameLogic; Edits = @(
        @{ Old = '{ constGame.update(state, step) } -> std::same_as<void>;'
           New = '{ game.update(state, step) } -> std::same_as<void>;' }) },

    @{ Name = "hra a logika: setup smi brat stav hodnotou nebo konstantni"; File = $gameLogic; Edits = @(
        @{ Old = '&& !requires(Game& game, const SimulationOf<Game>& state, SetupContext& context)'
           New = '&& requires(Game& game, SimulationOf<Game>& state, SetupContext& context)' }) },

    @{ Name = "hra a logika: update smi brat stav hodnotou nebo konstantni"; File = $gameLogic; Edits = @(
        @{ Old = '&& !requires(const Game& constGame, const SimulationOf<Game>& state, LogicStep& step)'
           New = '&& requires(const Game& constGame, SimulationOf<Game>& state, LogicStep& step)' }) },

    @{ Name = "hra a logika: krok logiky jde kopirovat"; File = $gameLogic; Edits = @(
        @{ Old = 'LogicStep(const LogicStep&) = delete;'
           New = '' }) },

    @{ Name = "logika: pocatecni stav se nepublikuje"; File = $logicPipeline; Edits = @(
        @{ Old = 'publish(time);'
           New = '' }) },

    @{ Name = "logika: pocatecni stav se publikuje pred setup"; File = $logicPipeline; Edits = @(
        @{ Old = 'game.setup(context, state);'
           New = '' },
        @{ Old = 'publish(time);'
           New = 'publish(time); game.setup(context, state);' }) },

    @{ Name = "logika: vstup se pred krokem nezmrazi"; File = $logicPipeline; Edits = @(
        @{ Old = 'input.keyboard.update();'
           New = '' }) },

    @{ Name = "logika: vstup se zmrazi az po kroku"; File = $logicPipeline; Edits = @(
        @{ Old = 'input.keyboard.update();'
           New = '' },
        @{ Old = 'std::as_const(game).update(state, logicStep);'
           New = 'std::as_const(game).update(state, logicStep); input.keyboard.update();' }) },

    @{ Name = "logika: krok dostane cas kroku misto jeho delky"; File = $logicPipeline; Edits = @(
        @{ Old = 'LogicStep logicStep(static_cast<float>(dt), input, textures, meshes, rendering);'
           New = 'LogicStep logicStep(static_cast<float>(tickTime), input, textures, meshes, rendering);' }) },

    @{ Name = "logika: stav se publikuje pred update"; File = $logicPipeline; Edits = @(
        @{ Old = 'publish(tickTime);'
           New = '' },
        @{ Old = 'std::as_const(game).update(state, logicStep);'
           New = 'publish(tickTime); std::as_const(game).update(state, logicStep);' }) },

    @{ Name = "logika: publikuje se s delkou kroku misto casu kroku"; File = $logicPipeline; Edits = @(
        @{ Old = 'publish(tickTime);'
           New = 'publish(dt);' }) },

    @{ Name = "logika: publikace nenese cas kroku"; File = $logicSnapshot; Edits = @(
        @{ Old = 'out.tickTime = tickTime;'
           New = '' }) },

    @{ Name = "logika: do publikace se nezkopiruje stav sveta"; File = $logicSnapshot; Edits = @(
        @{ Old = 'out.state = state;'
           New = '' }) },

    # ---- rostouci stav hry (Engine-18) ----
    @{ Name = "roste: misto na slozeni neni kopie stavu"; File = $logicSnapshot; Edits = @(
        @{ Old = 'out.work.blended = out.state;'
           New = '' }) },
    @{ Name = "roste: draw list roste jen na pozadovanou velikost"; File = $logicSnapshot; Edits = @(
        @{ Old = '(std::max)(needed, have * 2)'
           New = 'needed' }) },
    @{ Name = "roste: draw list se vyrabi pri kazdem publikovani"; File = $logicSnapshot; Edits = @(
        @{ Old = '        if (needed > have || !out.work.draw)
        {
            out.work.draw = std::make_unique<DrawStorage>((std::max)(needed, have * 2));
        }'
           New = '
            out.work.draw = std::make_unique<DrawStorage>((std::max)(needed, have * 2));' }) },
    @{ Name = "roste: draw list se nezvetsuje"; File = $logicSnapshot; Edits = @(
        @{ Old = 'if (needed > have || !out.work.draw)'
           New = 'if (!out.work.draw)' }) },
    @{ Name = "roste: snimek pouzije draw list ze startu"; File = $framePipeline; Edits = @(
        @{ Old = 'storage = newer.work.draw.get();'
           New = '' }) },
    @{ Name = "roste: kresli se novejsi stav misto slozeneho"; File = $framePipeline; Edits = @(
        @{ Old = 'drawn = &newer.work.blended;'
           New = 'drawn = &newer.state;' }) },
    @{ Name = "roste: stav se do historie kopiruje"; File = $framePipeline; Edits = @(
        @{ Old = 'logicStates.takeInto(history.advance_and_get_current());'
           New = '*history.advance_and_get_current() = Snapshot{ logicStates.get_read_buffer().tickTime, logicStates.get_read_buffer().state };' }) },
    @{ Name = "roste: prevzaty snimek zustane i v obehu"; File = $tripleBuffer; Edits = @(
        @{ Old = 'std::swap(buffers[consumer_idx], other);'
           New = 'std::swap(buffers[producer_idx], other);' }) },
    @{ Name = "roste: nedostatek pameti shodi logiku"; File = $logicPipeline; Edits = @(
        @{ Old = 'publishFailing = true;'
           New = 'throw;' }) },

    @{ Name = "roste: do SlerpInto jde neorezana alfa"; File = $framePipeline; Edits = @(
        @{ Old = 'interpolateStateInto(newer.work.blended, older.state, newer.state, static_cast<float>(pick.alpha));'
           New = 'interpolateStateInto(newer.work.blended, older.state, newer.state, static_cast<float>(pick.alphaRaw));' }) },
    @{ Name = "roste: draw list je ze starsiho snimku"; File = $framePipeline; Edits = @(
        @{ Old = 'storage = newer.work.draw.get();'
           New = 'storage = older.work.draw.get();' }) },
    @{ Name = "roste: SlerpInto se nevyzaduje"; File = $source; Edits = @(
        @{ Old = '
        && (HasSlerpInto<typename Game::State> || HasLerpInto<typename Game::State>)'
           New = '' }) },
    @{ Name = "roste: spatny tvar kapacity projde"; File = $source; Edits = @(
        @{ Old = '
        && (HasDrawListCapacityOfState<Game> || !MentionsDrawListCapacity<Game>)'
           New = '' }) },
    @{ Name = "roste: nedostatek pameti pri startu bez popisu"; File = $logicPipeline; Edits = @(
        @{ Old = 'throw std::runtime_error("logika: na pocatecni stav hry nestaci pamet");'
           New = 'throw;' }) },

    # ---- casy snimku (Chyba-27) ----
    @{ Name = "fps: plne pole prepise nejnovejsi cas"; File = $frameRate; Edits = @(
        @{ Old = '{
            dropOldest();
            overflowed = true;'
           New = '{
            --count;
            overflowed = true;' }) },
    @{ Name = "fps: pri plnem poli se deli celym oknem"; File = $frameRate; Edits = @(
        @{ Old = 'if (overflowed)'
           New = 'if (false)' }) },
    @{ Name = "fps: cas na kraji okna vypadne"; File = $frameRate; Edits = @(
        @{ Old = 'at(0) < time - window)'
           New = 'at(0) <= time - window)' }) },
    @{ Name = "fps: percentil bez razeni"; File = $frameRate; Edits = @(
        @{ Old = 'std::sort(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(frames));'
           New = '' }) },
    @{ Name = "fps: percentil alokuje"; File = $frameRate; Edits = @(
        @{ Old = 'const size_t frames = count - 1;'
           New = 'const size_t frames = count - 1; sorted = std::vector<double>(times.size());' }) },

    @{ Name = "logika: zadost o ukonceni se nezapamatuje"; File = $logicPipeline; Edits = @(
        @{ Old = '            if (logicStep.quitRequested())
            {
                quit = true;
            }'
           New = '' }) },

    @{ Name = "logika: po zadosti o ukonceni se krokuje dal"; File = $logicPipeline; Edits = @(
        @{ Old = '            if (quit)
            {
                return;
            }'
           New = '' }) },

    @{ Name = "obrazovka: smallest vybere nejvetsi"; File = $monitorSelect; Edits = @(
        @{ Old = 'area < bestArea'
           New = 'area > bestArea' }) },

    @{ Name = "obrazovka: pri shode plochy ma prednost hlavni"; File = $monitorSelect; Edits = @(
        @{ Old = 'best->isPrimary && !m.isPrimary'
           New = '!best->isPrimary && m.isPrimary' }) },

    @{ Name = "obrazovka: primary vrati vedlejsi"; File = $monitorSelect; Edits = @(
        @{ Old = 'if (m.isPrimary)'
           New = 'if (!m.isPrimary)' }) },

    @{ Name = "obrazovka: secondary vrati hlavni"; File = $monitorSelect; Edits = @(
        @{ Old = 'if (!m.isPrimary)'
           New = 'if (m.isPrimary)' }) },

    @{ Name = "obrazovka: poradi posunute o jedna"; File = $monitorSelect; Edits = @(
        @{ Old = 'if (idx < monitors.size())
            {
                return monitors[idx].name;'
           New = 'if (idx + 1 < monitors.size())
            {
                return monitors[idx + 1].name;' }) },

    @{ Name = "obrazovka: prilis velke cislo pretece"; File = $monitorSelect; Edits = @(
        @{ Old = '                if (idx >= monitors.size())
                {
                    break;
                }'
           New = '' }) },

    @{ Name = "demo: krok logiky na ESC nepozada o ukonceni"; File = $demoGame; Edits = @(
        @{ Old = '        if (step.input.keyboard.wasPressed(KeyMap::KEY_ESC))
        {
            step.requestQuit();
        }'
           New = '' }) },

    @{ Name = "demo: krok logiky na plyn nezrychli"; File = $demoGame; Edits = @(
        @{ Old = 'car.speedUp(3 * dt);'
           New = '' }) },

    @{ Name = "beh: zadost hry o konec se nepreda"; File = $hostRun; Edits = @(
        @{ Old = 'logic.quitRequested() || rendering->failed()'
           New = 'rendering->failed()' }) },
    @{ Name = "beh: selhani vykreslovani hru nezastavi"; File = $hostRun; Edits = @(
        @{ Old = 'logic.quitRequested() || rendering->failed()'
           New = 'logic.quitRequested()' }) },
    @{ Name = "beh: vyjimka z vykreslovani se ztrati"; File = $hostRun; Edits = @(
        @{ Old = '                // vyjimka z vykreslovani se preda dal az po uklidu jeho vlakna
                if (rendering)'
           New = '                if (false)' }) },
    @{ Name = "beh: vyjimka z logiky se ztrati"; File = $hostRun; Edits = @(
        @{ Old = '        logicThread.rethrowIfFailed();'
           New = '' }) },
    @{ Name = "beh: na vznik backendu se neceka"; File = $hostRun; Edits = @(
        @{ Old = '                // logiky - vlakno okna mezitim dal pumpuje zpravy.
                rendering->waitUntilReady();'
           New = '' }) },
    @{ Name = "beh: vlakno ovladace vznikne vzdy"; File = $hostRun; Edits = @(
        @{ Old = 'if (settings.racingWheel)'
           New = 'if (true)' }) },
    @{ Name = "beh: okno se pri konci neschova"; File = $hostRun; Edits = @(
        @{ Old = '                platform.hide();
                if (rendering)'
           New = '                if (rendering)' }) },
    @{ Name = "beh: zavreni okna se nepreda"; File = $hostPlatform; Edits = @(
        @{ Old = 'void closeRequested() noexcept
        {
            running.stop();
        }'
           New = 'void closeRequested() noexcept { }' }) },
    @{ Name = "beh: ztrata fokusu nepusti klavesy"; File = $hostPlatform; Edits = @(
        @{ Old = 'input.keyboard.releaseAll();'
           New = '' }) },
    @{ Name = "beh: ztrata fokusu nepusti mys"; File = $hostPlatform; Edits = @(
        @{ Old = 'input.mouse.releaseAll();'
           New = '' }) },
    @{ Name = "beh: zmena velikosti okna se nepreda"; File = $hostPlatform; Edits = @(
        @{ Old = 'resizeRequest.set({ width, height });'
           New = '(void)width; (void)height;' }) },
    @{ Name = "beh: na ovladac se ceka bez pumpovani"; File = $hostRun; Edits = @(
        @{ Old = '            platform.pumpUntil(controllerFinished);
'
           New = '' }) },
    @{ Name = "beh: logika bez priority"; File = $hostRun; Edits = @(
        @{ Old = '                OS::setThreadPriority(ThreadPriority::Highest);
'
           New = '' }) },
    @{ Name = "beh: titulek bez jmena aplikace"; File = $renderSession; Edits = @(
        @{ Old = '.appName = surroundings.settings.title,'
           New = '' }) },
    @{ Name = "opengl: chybejici funkce ovladace projde"; File = $glApi; Edits = @(
        @{ Old = '                if (!function)
                {
                    throw std::runtime_error(std::string("OpenGL: ovladac nema funkci ") + name);
                }'
           New = '' }) },
    @{ Name = "opengl: nepovedeny target po sobe neuklidi"; File = $targetGl; Edits = @(
        @{ Old = '                release();
                throw;'
           New = '                throw;' }) },
    @{ Name = "opengl: nedostatek pameti pro target projde"; File = $targetGl; Edits = @(
        @{ Old = 'if (const uint32_t error = api.takeError(); error != gl::kNoError)'
           New = 'if (const uint32_t error = api.takeError(); false)' }) },
    @{ Name = "opengl: neuplny framebuffer projde"; File = $targetGl; Edits = @(
        @{ Old = 'status != gl::kFramebufferComplete)'
           New = 'false)' }) },
    @{ Name = "opengl: stara chyba se pricte novemu targetu"; File = $backendGl; Edits = @(
        @{ Old = '            keepDrawError();
            RenderTargetDescriptor descriptor = wanted;'
           New = '            RenderTargetDescriptor descriptor = wanted;' }) },
    @{ Name = "opengl: chyba kresleni pred vznikem targetu se ztrati"; File = $backendGl; Edits = @(
        @{ Old = 'if (drawError == gl::kNoError)
            {
                drawError = error;
            }'
           New = 'drawError = error;' }) },
    @{ Name = "opengl: hloubka se maze do barevneho targetu"; File = $backendGl; Edits = @(
        @{ Old = 'depth && depth->isDepth())'
           New = 'depth)' }) },
    @{ Name = "opengl: barva se maze do hloubky"; File = $backendGl; Edits = @(
        @{ Old = 'return t && !t->isDepth() ? t : nullptr;'
           New = 'return t;' }) },
    @{ Name = "opengl: targety zanikaji az po kontextu"; File = $backendGl; Edits = @(
        @{ Old = '        GlContext context;
        GLApi api;
        GeometryPipelineGL geometry;
        TriangleCounterGL counter;
        TargetRegistry<RenderTargetGL> targets;'
           New = '        GLApi api;
        TargetRegistry<RenderTargetGL> targets;
        GlContext context;
        GeometryPipelineGL geometry;
        TriangleCounterGL counter;' }) },
    @{ Name = "opengl: streamovana textura se odmitne"; File = $backendGl; Edits = @(
        @{ Old = '}
            return true;'
           New = '}
            return false;' }) },
    @{ Name = "opengl: zanik kontextu vypne cizi"; File = $contextWgl; Edits = @(
        @{ Old = 'if (wglGetCurrentContext() == context)
                {
                    wglMakeCurrent(nullptr, nullptr);
                }'
           New = 'wglMakeCurrent(nullptr, nullptr);' }) },
    @{ Name = "opengl: target neuvolni texturu"; File = $targetGl; Edits = @(
        @{ Old = '}
            if (texture)
            {
                api.DeleteTextures(1, &texture);
            }'
           New = '}' }) },
    @{ Name = "opengl: cteni chyb bez konce"; File = $glApi; Edits = @(
        @{ Old = 'i < 16 && first'
           New = 'first' }) },
    @{ Name = "opengl: nepovedeny snimek vyda obraz"; File = $backendGl; Edits = @(
        @{ Old = '                frameFailing = true;
                return {};'
           New = '                frameFailing = true;' }) },
    @{ Name = "opengl: selhani snimku se hlasi porad"; File = $backendGl; Edits = @(
        @{ Old = '                if (!frameFailing)
                {
                    Core::Log::error("OpenGL: snimek selhal, chyba 0x%04X%s (dalsi se nehlasi, dokud se snimek nepovede)",
                                     static_cast<unsigned>(error), error == gl::kContextLost ? " - ztraceny kontext" : "");
                }'
           New = '                    Core::Log::error("OpenGL: snimek selhal, chyba 0x%04X%s (dalsi se nehlasi, dokud se snimek nepovede)",
                                     static_cast<unsigned>(error), error == gl::kContextLost ? " - ztraceny kontext" : "");' }) },
    @{ Name = "opengl: po uspechu se dalsi selhani neohlasi"; File = $backendGl; Edits = @(
        @{ Old = '            frameFailing = false;
            return'
           New = '            return' }) },
    @{ Name = "opengl: barva s prohozenou cervenou a modrou"; File = $backendGl; Edits = @(
        @{ Old = '{ float(c.r) / 255.0f, float(c.g) / 255.0f, float(c.b) / 255.0f,'
           New = '{ float(c.b) / 255.0f, float(c.g) / 255.0f, float(c.r) / 255.0f,' }) },
    @{ Name = "opengl: hloubka se nemaze"; File = $backendGl; Edits = @(
        @{ Old = '            {
                api.ClearNamedFramebufferfv(depth->framebuffer, gl::kDepth, 0, &kDepthFar);
            }'
           New = '                {}' }) },
    @{ Name = "opengl: hloubka se maze na nulu"; File = $backendGl; Edits = @(
        @{ Old = 'kDepthFar = 1.0f;'
           New = 'kDepthFar = 0.0f;' }) },
    @{ Name = "opengl: zmena rozmeru se neprovede"; File = $backendGl; Edits = @(
        @{ Old = '            targets.reset(h, api, descriptor);
'
           New = '' }) },
    @{ Name = "opengl: textura se vyda jako snimek"; File = $targetGl; Edits = @(
        @{ Old = 'if (!depth && !isShaderResource())'
           New = 'if (!depth)' }) },
    @{ Name = "opengl: kontext po sobe na vlakne nic neaktivuje"; File = $contextWgl; Edits = @(
        @{ Old = '            if (!wglMakeCurrent(dc, context))
            {
                fail("wglMakeCurrent (4.6)");
            }'
           New = '' }) },
    @{ Name = "opengl: obraz vzhuru nohama"; File = $geometryGl; Edits = @(
        @{ Old = 'api.ClipControl(gl::kUpperLeft'
           New = 'api.ClipControl(0x8CA1' }) },
    @{ Name = "opengl: vzdalenejsi vyhrava"; File = $geometryGl; Edits = @(
        @{ Old = 'gl::kNegativeOneToOne);
                api.DepthFunc(gl::kLess);'
           New = 'gl::kNegativeOneToOne);
                api.DepthFunc(0x0204);' }) },
    @{ Name = "opengl: hloubka se netestuje"; File = $geometryGl; Edits = @(
        @{ Old = 'if (depth)
            {
                api.Enable(gl::kDepthTest);
            }
            else'
           New = 'if (!depth)' }) },
    @{ Name = "opengl: hloubka zustane pripojena"; File = $geometryGl; Edits = @(
        @{ Old = 'if (attachedDepth != depthTexture || depthTexture == 0)'
           New = 'if (depthTexture != 0)' }) },
    @{ Name = "opengl: drat s hloubkou"; File = $geometryGl; Edits = @(
        @{ Old = 'bindTargets(*color, wired ? nullptr : depth);'
           New = 'bindTargets(*color, depth);' }) },
    @{ Name = "opengl: po dratu se neplni"; File = $geometryGl; Edits = @(
        @{ Old = '            if (wired)
            {
                api.PolygonMode(gl::kFrontAndBack, gl::kFill);
            }'
           New = '' }) },
    @{ Name = "opengl: orez os zustane zapnuty"; File = $geometryGl; Edits = @(
        @{ Old = 'api.Scissor(axis.left, axis.top, axis.right - axis.left, axis.bottom - axis.top);
            api.DrawArrays(gl::kLines, 0, 6);
            api.Disable(gl::kScissorTest);   // clear by se jinak orezal taky'
           New = 'api.Scissor(axis.left, axis.top, axis.right - axis.left, axis.bottom - axis.top);
            api.DrawArrays(gl::kLines, 0, 6);' }) },
    @{ Name = "opengl: osy mimo viewport"; File = $geometryGl; Edits = @(
        @{ Old = 'api.Enable(gl::kScissorTest);
            api.Scissor(axis.left'
           New = 'api.Scissor(axis.left' }) },
    @{ Name = "karta: viewport posunuty svisle"; File = $drawConstants; Edits = @(
        @{ Old = 'out[3] = 1.0f - (2.0f'
           New = 'out[3] = -1.0f + (2.0f' }) },
    @{ Name = "opengl: Lambert bez svetla"; File = $glslMeshFragment; Edits = @(
        @{ Old = '        return gleaming(lit, gleam);'
           New = '        return base;' }) },
    @{ Name = "opengl: shader Solid se sviti"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'if (id == kLambert || id == kSmooth)'
           New = 'if (id == kLambert || id == kSmooth || id == 0)' }) },
    @{ Name = "karta: zakriveni se nepouzije"; File = $drawConstants; Edits = @(
        @{ Old = 'std::memcpy(u[kVertexBlockRow], block.data, sizeof(block.data));'
           New = '' }) },
    @{ Name = "opengl: chyba prekladu shaderu bez textu"; File = $vertexProgramsGl; Edits = @(
        @{ Old = 'log = "preklad: " + shaderLogWithFilesGL(text, stage.source.files);'
           New = '' }) },
    @{ Name = "opengl: nepovedena priprava kresleni neuklidi"; File = $geometryGl; Edits = @(
        @{ Old = '{
                release();'
           New = '{' }) },
    @{ Name = "opengl: ambient se nepricte"; File = $glslMeshCommon; Edits = @(
        @{ Old = 'min(u[10].rgb + clamp'
           New = 'min(clamp' }) },
    @{ Name = "opengl: normala obracene"; File = $glslMeshVertex; Edits = @(
        @{ Old = 'cross(b.view - a.view, c.view - a.view)'
           New = 'cross(c.view - a.view, b.view - a.view)' }) },
    @{ Name = "opengl: po vlozenem souboru nesedi radky"; File = $shaderGl; Edits = @(
        @{ Old = '"#line " + std::to_string(line + 1)'
           New = '"#line " + std::to_string(line)' }) },
    @{ Name = "opengl: po vlozenem souboru nesedi soubor"; File = $shaderGl; Edits = @(
        @{ Old = 'std::to_string(line + 1) + " " + number'
           New = 'std::to_string(line + 1) + " 0"' }) },
    @{ Name = "opengl: neznamy vlozeny soubor se tise vynecha"; File = $shaderGl; Edits = @(
        @{ Old = 'throw std::runtime_error("OpenGL: " + std::string(file.name) + "(" + std::to_string(line) + "): neznamy soubor ''" + std::string(name) + "''");'
           New = 'continue;' }) },
    @{ Name = "opengl: vkladani v kruhu se nepozna"; File = $shaderGl; Edits = @(
        @{ Old = 'if (depth > kMaxDepth)'
           New = 'if (false)' }) },
    @{ Name = "opengl: rozsireni pro nastroje dostane i ovladac"; File = $shaderGl; Edits = @(
        @{ Old = 'if (!code.starts_with("#extension GL_GOOGLE_include_directive"))
                    {
                        out.text += row;
                    }'
           New = 'out.text += row;' }) },
    @{ Name = "opengl: misto vertex shaderu klienta se vlozi vychozi"; File = $shaderGl; Edits = @(
        @{ Old = '{ "VertexProgram.glsl", &vertexProgram }'
           New = '{ "VertexProgram.glsl", &Assets::Glsl::VertexProgram_glsl }' }) },
    @{ Name = "opengl: hlaseni ovladace jen v jednom tvaru"; File = $shaderGl; Edits = @(
        @{ Old = '(log[after] == '':'' || log[after] == ''('')'
           New = 'log[after] == '':''' }) },
    @{ Name = "opengl: neznamy soubor v hlaseni ovladace"; File = $shaderGl; Edits = @(
        @{ Old = 'after > at && number < files.size()'
           New = 'after > at' }) },
    @{ Name = "opengl: zakriveni jen ve svetle"; File = $glslEarth; Edits = @(
        @{ Old = 'v.clip -= block(1) * drop;'
           New = '' }) },
    @{ Name = "opengl: drat trcici ze zaberu se kresli"; File = $glslMeshVertex; Edits = @(
        @{ Old = 'u[4].y != 0.0 && !('
           New = 'false && !(' }) },
    @{ Name = "opengl: trojuhelnik vedle viewportu se kresli"; File = $glslMeshVertex; Edits = @(
        @{ Old = 'return any(low) || any(high);'
           New = 'return false;' }) },
    @{ Name = "opengl: nedostatek pameti pro mesh projde"; File = $meshGl; Edits = @(
        @{ Old = 'if (const uint32_t error = api.takeError(); error != gl::kNoError)'
           New = 'if (const uint32_t error = api.takeError(); false)' }) },
    @{ Name = "opengl: nepovedeny mesh po sobe neuklidi"; File = $meshGl; Edits = @(
        @{ Old = '{
                release();'
           New = '{' }) },
    @{ Name = "opengl: prilis velky mesh projde"; File = $meshGl; Edits = @(
        @{ Old = 'if (bytes > maxBytes)'
           New = 'if (false)' }) },
    @{ Name = "opengl: po zmene rozmeru se kresli do stare textury"; File = $backendGl; Edits = @(
        @{ Old = '            targets.reset(h, api, descriptor);
            geometry.forgetTargets();'
           New = '            targets.reset(h, api, descriptor);' }) },
    @{ Name = "opengl: hloubka jineho rozmeru se pripoji"; File = $backendGl; Edits = @(
        @{ Old = 'return d && d->isDepth() && d->descriptor.width == color.descriptor.width
                && d->descriptor.height == color.descriptor.height && d->descriptor.samples == color.descriptor.samples ? d : nullptr;'
           New = 'return d && d->isDepth() ? d : nullptr;' }) },
    @{ Name = "opengl: ovladac bez bufferu ve vertex shaderu projde"; File = $geometryGl; Edits = @(
        @{ Old = 'if (vertexBuffers < 6)'
           New = 'if (false)' }) },
    @{ Name = "opengl: mesh nahrany bez normal"; File = $meshGl; Edits = @(
        @{ Old = '                if (!mesh.normals.empty())
                {
                    normals = upload(mesh.normals, maxBufferBytes, gl::kDynamicStorageBit);
                }'
           New = '' }) },
    @{ Name = "opengl: mesh nahrany bez UV"; File = $meshGl; Edits = @(
        @{ Old = 'mesh.uvs.empty() ? std::vector<float>'
           New = 'true ? std::vector<float>' }) },
    @{ Name = "opengl: textura s prohozenou cervenou a modrou"; File = $textureGl; Edits = @(
        @{ Old = 'gl::kBgra, gl::kUnsignedInt8888Rev'
           New = '0x1908, gl::kUnsignedInt8888Rev' }) },
    @{ Name = "opengl: staticka textura bez zmensenych urovni"; File = $textureGl; Edits = @(
        @{ Old = 'api.GenerateTextureMipmap(texture);'
           New = '' }) },
    @{ Name = "opengl: zmensena textura bez vyberu urovne"; File = $textureGl; Edits = @(
        @{ Old = 'int32_t(gl::kLinearMipmapLinear)'
           New = '0x2601' }) },
    @{ Name = "opengl: dynamicka textura se zmensenymi urovnemi"; File = $backendGl; Edits = @(
        @{ Old = 'if (texture.dynamic)'
           New = 'if (false)' }) },
    @{ Name = "opengl: nedostatek pameti pro texturu projde"; File = $textureGl; Edits = @(
        @{ Old = 'if (const uint32_t error = api.takeError(); error != gl::kNoError)'
           New = 'if (const uint32_t error = api.takeError(); false)' }) },
    @{ Name = "opengl: nepovedena textura po sobe neuklidi"; File = $textureGl; Edits = @(
        @{ Old = '                api.DeleteTextures(1, &texture);
                fail'
           New = '                fail' }) },
    @{ Name = "opengl: stara chyba se pricte nove texture"; File = $backendGl; Edits = @(
        @{ Old = '            keepDrawError();
            Texture fresh;'
           New = '            Texture fresh;' }) },
    @{ Name = "opengl: neplatna textura se nahraje"; File = $backendGl; Edits = @(
        @{ Old = '{
            if (!texture.isValid())
            {
                return;
            }'
           New = '{' }) },
    @{ Name = "opengl: textura se tvari jako nenahrana"; File = $backendGl; Edits = @(
        @{ Old = 'return textures.find(h) != nullptr;'
           New = 'return false;' }) },
    @{ Name = "opengl: z dlouhe davky se nakresli jen zacatek"; File = $geometryGl; Edits = @(
        @{ Old = 'first < count; first += kInstancesPerDraw'
           New = 'first < count && first == 0; first += kInstancesPerDraw' }) },
    @{ Name = "opengl: dalsi cast davky opakuje prvni"; File = $geometryGl; Edits = @(
        @{ Old = 'items[first + i]'
           New = 'items[i]' }) },
    @{ Name = "opengl: bez filtru se vzorkuje s filtrem"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'return levels(texelFetch(image, min(ivec2(fract(vUv) * vec2(size)), size - 1), 0));'
           New = 'return levels(textureLod(image, vUv, 0.0));' }) },
    @{ Name = "opengl: zaporne UV se neopakuje"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'ivec2(fract(vUv) * vec2(size))'
           New = 'ivec2(max(vUv, 0.0) * vec2(size))' }) },
    @{ Name = "opengl: textura bez svetla"; File = $glslMeshFragment; Edits = @(
        @{ Old = '.rgb * ivec3(shaded(full, sun, vView, n, relief, gleam) * 256.0)) >> 8;'
           New = '.rgb * 256) >> 8;' }) },
    @{ Name = "opengl: ladici odstin textury chybi"; File = $glslMeshFragment; Edits = @(
        @{ Old = '(lit * (ivec3(u[6].rgb) + 1)) >> 8'
           New = 'lit' }) },
    @{ Name = "opengl: bez textury neni barva instance"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'if (u[5].z == 0.0)'
           New = 'if (false)' }) },
    @{ Name = "opengl: bez textury chybi svetlo"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'if (id != kTexturedLit && id != kTexturedLitColored)'
           New = 'if (id != kTexturedLitColored)' }) },
    @{ Name = "karta: UvDebug podle targetu"; File = $drawConstants; Edits = @(
        @{ Old = 'set(u[5], 1.0f / float(area.width), 1.0f / float(area.height),'
           New = 'set(u[5], 1.0f / float(width), 1.0f / float(height),' }) },
    @{ Name = "opengl: hladka normala se nenormalizuje"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'n = len > 0.0 ? n / len :'
           New = 'n = len > 0.0 ? n :' }) },
    @{ Name = "opengl: nulova normala nema nahradu"; File = $glslMeshVertex; Edits = @(
        @{ Old = 'if (own != vec3(0.0))
        {
            vNormal = own;
        }'
           New = 'vNormal = own;' }) },
    @{ Name = "opengl: normala primo matici modelu"; File = $glslMeshVertex; Edits = @(
        @{ Old = 'n = vec3(dot(cross(b, c), n), dot(cross(c, a), n), dot(cross(a, b), n));'
           New = 'n = vec3(dot(a, n), dot(b, n), dot(c, n));' }) },
    @{ Name = "opengl: mlha podle hloubky misto vzdalenosti"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'u[7].w * w * sqrt(ray2);'
           New = 'u[7].w * w;' }) },
    @{ Name = "opengl: mlha bez vysky"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'if (u[2].x > 0.0)'
           New = 'if (false)' }) },
    @{ Name = "opengl: mlha bez zakriveni"; File = $glslMeshFragment; Edits = @(
        @{ Old = '        rise += u[2].w * (w * w * ray2 - rise * rise);
'
           New = '' }) },
    @{ Name = "karta: mlha se nepouzije"; File = $drawConstants; Edits = @(
        @{ Old = 'if (const Fog fog = drawingState.fog(); fogEnabled(fog))'
           New = 'if (const Fog fog = drawingState.fog(); false)' }) },
    @{ Name = "opengl: blok shaderu bez bufferu"; File = $geometryGl; Edits = @(
        @{ Old = 'mesh.normals ? mesh.normals : mesh.positions,'
           New = 'mesh.normals,' }) },
    @{ Name = "opengl: matice instance prohozene"; File = $glslMeshGeometry; Edits = @(
        @{ Old = 'vec4 mvp[4];
    vec4 modelView[4];'
           New = 'vec4 modelView[4];
    vec4 mvp[4];' }) },
    @{ Name = "opengl: mlha zmeni alfu"; File = $glslMeshFragment; Edits = @(
        @{ Old = 'c.rgb = (c.rgb * (256 - weight) + ivec3(u[7].rgb) * weight) >> 8;'
           New = 'c = (c * (256 - weight) + ivec4(u[7].rgb, 0) * weight) >> 8;' }) },
    @{ Name = "opengl: prilis velka textura projde ke karte"; File = $textureGl; Edits = @(
        @{ Old = 'if (int64_t(std::max(width, height)) <= largest)
        {
            return;
        }'
           New = 'return;' }) },
    @{ Name = "opengl: zachyceni barvy se neprovede"; File = $backendGl; Edits = @(
        @{ Old = 'if (!source || !destination || source == destination)
            {
                return;
            }'
           New = 'return;' }) },
    @{ Name = "opengl: zachyceni jineho rozmeru projde"; File = $backendGl; Edits = @(
        @{ Old = '            if (d.width != destination->descriptor.width || d.height != destination->descriptor.height)
            {
                return;
            }'
           New = '' }) },
    @{ Name = "opengl: zachyceni sam do sebe projde"; File = $backendGl; Edits = @(
        @{ Old = 'if (!source || !destination || source == destination)'
           New = 'if (!source || !destination )' }) },
    @{ Name = "opengl: zachycena hloubka obracene"; File = $glslDepthGrayFragment; Edits = @(
        @{ Old = 'clamp(1.0 - texelFetch'
           New = 'clamp(texelFetch' }) },
    @{ Name = "opengl: zachycena hloubka bez zesvetleni"; File = $glslDepthGrayFragment; Edits = @(
        @{ Old = 'floor(sqrt(sqrt(t)) * 255.0)'
           New = 'floor(t * 255.0)' }) },
    @{ Name = "opengl: zachycena hloubka jineho rozmeru projde"; File = $backendGl; Edits = @(
        @{ Old = 'if (!color || !depth || !depth->isDepth() || depth->descriptor.width != color->descriptor.width
                || depth->descriptor.height != color->descriptor.height)'
           New = 'if (!color || !depth || !depth->isDepth())' }) },
    @{ Name = "opengl: textura se cte, i kdyz se do ni kresli"; File = $backendGl; Edits = @(
        @{ Old = 'return color && texture == color->texture ? 0 : texture;'
           New = 'return texture;' }) },
    @{ Name = "opengl: dynamicka textura bez sveho obsahu"; File = $backendGl; Edits = @(
        @{ Old = '            uploadPixelsGL(api, targets.get(h).texture, texture);
'
           New = '' }) },
    @{ Name = "opengl: nepovedeny obsah dynamicke textury zustane"; File = $backendGl; Edits = @(
        @{ Old = '                targets.remove(h);
'
           New = '' }) },
    @{ Name = "opengl: po uvolneni textury se kresli do stare"; File = $backendGl; Edits = @(
        @{ Old = '                targets.remove(t);
                geometry.forgetTargets();'
           New = '                targets.remove(t);' }) },
    @{ Name = "opengl: textura jako target bez linearniho zmenseni"; File = $targetGl; Edits = @(
        @{ Old = 'if (!depth && isShaderResource())'
           New = 'if (false)' }) },
    @{ Name = "opengl: streamovany obsah zustane po selhani stary"; File = $backendGl; Edits = @(
        @{ Old = '            textureEvict(h, nullptr);
            keepDrawError();'
           New = '            keepDrawError();' }) },
    @{ Name = "opengl: stara chyba shodi streamovani"; File = $backendGl; Edits = @(
        @{ Old = '            keepDrawError();
            auto image'
           New = '            auto image' }) },
    @{ Name = "opengl: streamovane pixely uvolni render vlakno"; File = $backendGl; Edits = @(
        @{ Old = 'textures.put(h).image = std::move(image);
            if (retired)
            {
                *retired = std::move(texture);
            }'
           New = 'textures.put(h).image = std::move(image);' }) },
    @{ Name = "opengl: zmena meshe se neprenese"; File = $backendGl; Edits = @(
        @{ Old = '(*stored)->update(mesh);'
           New = '(void)stored;' }) },
    @{ Name = "opengl: zmena meshe s jinym poctem vrcholu projde"; File = $meshGl; Edits = @(
        @{ Old = '            if (vertexCount == 0 || mesh.positions.size() != vertexCount)
            {
                return;
            }'
           New = '' }) },
    @{ Name = "opengl: zmena meshe bez UV"; File = $meshGl; Edits = @(
        @{ Old = '            if (mesh.uvs.size() == vertexCount * 2)
            {
                write(uvs, mesh.uvs);
            }'
           New = '' }) },
    @{ Name = "opengl: zmena meshe s UV jine delky projde"; File = $meshGl; Edits = @(
        @{ Old = 'if (mesh.uvs.size() == vertexCount * 2)
            {
                write(uvs, mesh.uvs);
            }'
           New = 'write(uvs, mesh.uvs);' }) },
    @{ Name = "opengl: zmena meshe bez normal"; File = $meshGl; Edits = @(
        @{ Old = '            if (normals && mesh.normals.size() == vertexCount * 3)
            {
                write(normals, mesh.normals);
            }'
           New = '' }) },
    @{ Name = "opengl: statistika pocita i zahozene"; File = $glslTriangleCount; Edits = @(
        @{ Old = 'if ((a & b & c) == 0u && ('
           New = 'if ((' }) },
    @{ Name = "opengl: statistika pocita drat pres okraj"; File = $glslTriangleCount; Edits = @(
        @{ Old = '(u[4].y == 0.0 || (a | b | c) == 0u)'
           New = 'true' }) },
    @{ Name = "opengl: statistika bez vzdalenych rovin"; File = $glslTriangleCount; Edits = @(
        @{ Old = 'for (int i = 0; i < 3; ++i)'
           New = 'for (int i = 0; i < 2; ++i)' }) },
    @{ Name = "opengl: statistika jen z prvni instance"; File = $glslTriangleCount; Edits = @(
        @{ Old = 'uint instance = gl_WorkGroupID.y;'
           New = 'uint instance = 0u;' }) },
    @{ Name = "opengl: statistika bez posledni skupiny"; File = $counterGl; Edits = @(
        @{ Old = '(triangles + kTrianglesPerGroupGL - 1u) / kTrianglesPerGroupGL'
           New = 'triangles / kTrianglesPerGroupGL' }) },
    @{ Name = "opengl: statistika se po vyzvednuti nenuluje"; File = $counterGl; Edits = @(
        @{ Old = '            out.trianglesDrawn = drawn;
            zero();'
           New = '            out.trianglesDrawn = drawn;' }) },
    @{ Name = "opengl: statistika se prepnutim nezahodi"; File = $backendGl; Edits = @(
        @{ Old = '            counter.reset();'
           New = '' }) },
    @{ Name = "opengl: statistika bezi i vypnuta"; File = $backendGl; Edits = @(
        @{ Old = 'frameStatsOn && !shadowPass ? &counter : nullptr'
           New = '&counter' }) },
    @{ Name = "opengl: po statistice se kresli jejim programem"; File = $geometryGl; Edits = @(
        @{ Old = '                    counter->count(mesh.indexCount, part);
                    api.UseProgram(meshProgram);'
           New = '                    counter->count(mesh.indexCount, part);' }) },
    @{ Name = "opengl: statistika bez uniforem"; File = $geometryGl; Edits = @(
        @{ Old = 'if (counter)
            {
                counter->begin(*drawingState.vertexShader, constants.u[0]);'
           New = '{
                const float none[kMeshConstantRows * 4] = {};
                if (counter)
                {
                    counter->begin(*drawingState.vertexShader, none);
                }' }) },
    @{ Name = "opengl: statistika cte bez bariery"; File = $counterGl; Edits = @(
        @{ Old = '            uint32_t drawn = 0;
            api.Barrier(gl::kBufferUpdateBarrierBit);'
           New = '            uint32_t drawn = 0;' }) },
    @{ Name = "opengl: statistika obriho meshe nad mez karty"; File = $counterGl; Edits = @(
        @{ Old = 'std::min(groups, kMaxGroupsGL)'
           New = 'groups' }) },
    @{ Name = "opengl: uvolnena textura zustane na karte"; File = $backendGl; Edits = @(
        @{ Old = '            texture->image.reset();
'
           New = '' }) },
    @{ Name = "opengl: vyslovne OpenGL pusti DIB"; File = $backendChoice; Edits = @(
        @{ Old = 'return detail::requestedBackend(BackendKind::OpenGL,'
           New = 'return detail::requestedBackend(BackendKind::DIB,' }) },
    @{ Name = "opengl: volba se neulozi do ini"; File = $appConfig; Edits = @(
        @{ Old = 'case Request::OpenGL: return "opengl";'
           New = '' }) },
    @{ Name = "d3d12: hloubka se maze na nejbliz"; File = $targetD3D12; Edits = @(
        @{ Old = 'static constexpr float kDepthFar = 1.0f;'
           New = 'static constexpr float kDepthFar = 0.0f;' }) },
    @{ Name = "d3d12: radky snimku bez ohledu na delku radku karty"; File = $backendD3D12; Edits = @(
        @{ Old = 'static_cast<const uint8_t*>(mapped) + y * rowPitch'
           New = 'static_cast<const uint8_t*>(mapped) + y * rowBytes' }) },
    @{ Name = "d3d12: cteni snimku saha za konec pameti"; File = $backendD3D12; Edits = @(
        @{ Old = 'rowPitch * (d.height - 1) + rowBytes'
           New = 'rowPitch * d.height' }) },
    @{ Name = "d3d12: textura se po precteni nevrati ke kresleni"; File = $backendD3D12; Edits = @(
        @{ Old = 'transitionD3D12(list, color.picture(), D3D12_RESOURCE_STATE_COPY_SOURCE, color.drawState());'
           New = '' }) },
    @{ Name = "d3d12: stary target zanikne pred dokoncenim prikazu"; File = $backendD3D12; Edits = @(
        @{ Old = 'verifyD3D12(submitAndWait(), "zmena rozmeru targetu");'
           New = '' }) },
    @{ Name = "d3d12: maze se i prohozena hloubka"; File = $backendD3D12; Edits = @(
        @{ Old = 'depth && depth->isDepth()'
           New = 'depth' }) },
    @{ Name = "d3d12: maze se i prohozena barva"; File = $backendD3D12; Edits = @(
        @{ Old = 'return t && !t->isDepth() ? t : nullptr;'
           New = 'return t;' }) },
    @{ Name = "d3d12: ztracena karta se hlasi kazdy snimek"; File = $backendD3D12; Edits = @(
        @{ Old = 'frameFailing = true;'
           New = '' }) },
    @{ Name = "d3d12: neuspech predani se prehlidne"; File = $queueD3D12; Edits = @(
        @{ Old = 'return FAILED(result) ? result : reopened;'
           New = 'return reopened;' }) },
    @{ Name = "d3d12: na kartu se neceka"; File = $queueD3D12; Edits = @(
        @{ Old = '                    if (SUCCEEDED(result))
                    {
                        result = wait();
                    }'
           New = '' }) },
    @{ Name = "d3d12: prilis velky target se nepozna"; File = $targetD3D12; Edits = @(
        @{ Old = ' || descriptor.width > kMaxSide || descriptor.height > kMaxSide'
           New = '' }) },
    @{ Name = "d3d12: po povedenem snimku se dalsi porucha nehlasi"; File = $backendD3D12; Edits = @(
        @{ Old = 'frameFailing = false;
            return { target.readback'
           New = 'return { target.readback' }) },
    @{ Name = "d3d12: neotevreny seznam se vydava za uspech"; File = $queueD3D12; Edits = @(
        @{ Old = 'HRESULT result = E_FAIL;'
           New = 'HRESULT result = S_OK;' }) },
    @{ Name = "d3d12: zadna hloubka 0 az 1"; File = $hlslMeshVertex; Edits = @(
        @{ Old = 'clip.z = 0.5 * (clip.z + clip.w);'
           New = '' }) },
    @{ Name = "d3d12: osy bez prevodu hloubky"; File = $hlslAxisVertex; Edits = @(
        @{ Old = 'clip.z = 0.5 * (clip.z + clip.w);'
           New = '' }) },
    @{ Name = "d3d12: mlha podle prevracene hloubky"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'float w = position.w;'
           New = 'float w = 1.0 / position.w;' }) },
    @{ Name = "d3d12: ambient se nepricte"; File = $hlslMeshCommon; Edits = @(
        @{ Old = 'min(u[10].rgb + saturate'
           New = 'min(saturate' }) },
    @{ Name = "d3d12: mesh mimo viewport je videt"; File = $hlslMeshVertex; Edits = @(
        @{ Old = 'if (outside(a.clip, b.clip, c.clip)
        || '
           New = 'if (' }) },
    @{ Name = "d3d12: drat trcici ze zaberu je videt"; File = $hlslMeshVertex; Edits = @(
        @{ Old = 'u[4].y != 0.0 && '
           New = 'false && ' }) },
    @{ Name = "d3d12: hladka normala se nepouzije"; File = $hlslMeshVertex; Edits = @(
        @{ Old = '        if (any(smoothNormal != 0.0))
        {
            v.normal = smoothNormal;
        }'
           New = '' }) },
    @{ Name = "d3d12: hladka normala se nenormalizuje"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'n = len > 0.0 ? n / len :'
           New = 'n = len > 0.0 ? n :' }) },
    @{ Name = "d3d12: neafinni model bez deleni"; File = $hlslMeshGeometry; Edits = @(
        @{ Old = 'view.w != 1.0 ? view.xyz / view.w : view.xyz'
           New = 'view.xyz' }) },
    @{ Name = "d3d12: zakriveni opacnym smerem"; File = $hlslEarth; Edits = @(
        @{ Old = 'v.clip -= block(1) * drop;'
           New = 'v.clip += block(1) * drop;' }) },
    @{ Name = "d3d12: vzdalenejsi vyhrava"; File = $geometryD3D12; Edits = @(
        @{ Old = 'D3D12_COMPARISON_FUNC_LESS;'
           New = 'D3D12_COMPARISON_FUNC_GREATER;' }) },
    @{ Name = "d3d12: hloubka se nezapisuje"; File = $geometryD3D12; Edits = @(
        @{ Old = 'D3D12_DEPTH_WRITE_MASK_ALL'
           New = 'D3D12_DEPTH_WRITE_MASK_ZERO' }) },
    @{ Name = "d3d12: odvracene plochy zmizi"; File = $geometryD3D12; Edits = @(
        @{ Old = 'D3D12_CULL_MODE_NONE'
           New = 'D3D12_CULL_MODE_BACK' }) },
    @{ Name = "d3d12: drat s vyplni"; File = $geometryD3D12; Edits = @(
        @{ Old = 'mode.wired ? D3D12_FILL_MODE_WIREFRAME : D3D12_FILL_MODE_SOLID'
           New = 'D3D12_FILL_MODE_SOLID' }) },
    @{ Name = "d3d12: osy mimo viewport"; File = $geometryD3D12; Edits = @(
        @{ Old = 'D3D12_RECT area{ axis.left, axis.top, axis.right, axis.bottom };'
           New = 'D3D12_RECT area{ 0, 0, LONG(color.descriptor.width), LONG(color.descriptor.height) };' }) },
    @{ Name = "d3d12: z dlouhe davky se nakresli jen zacatek"; File = $geometryD3D12; Edits = @(
        @{ Old = 'first < count; first += kInstancesPerDraw'
           New = 'first < count && first == 0; first += kInstancesPerDraw' }) },
    @{ Name = "d3d12: dalsi cast davky opakuje prvni"; File = $geometryD3D12; Edits = @(
        @{ Old = 'items[first + i]'
           New = 'items[i]' }) },
    @{ Name = "d3d12: vertex shader bez HLSL projde"; File = $geometryD3D12; Edits = @(
        @{ Old = 'if (!shader.hlsl)'
           New = 'if (false)' }) },
    @{ Name = "d3d12: neohlaseny shader se hlasi porad"; File = $geometryD3D12; Edits = @(
        @{ Old = 'missingShaderReported = true;'
           New = '' }) },
    @{ Name = "d3d12: bez textury chybi svetlo"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'if (id != kTexturedLit && id != kTexturedLitColored)'
           New = 'if (id != kTexturedLitColored)' }) },
    @{ Name = "d3d12: mesh bez dat na karte"; File = $meshMemoryD3D12; Edits = @(
        @{ Old = 'list->CopyBufferRegion(target.buffer.Get(), target.used, copy.buffer.Get(), copy.used, bytes);'
           New = '' }) },
    @{ Name = "d3d12: kopie meshe po snimku zacina ve stavu pro cteni"; File = $meshMemoryD3D12; Edits = @(
        @{ Old = 'block.readable = false;'
           New = '' }) },
    @{ Name = "d3d12: mesh vetsi nez blok dostane maly"; File = $meshMemoryD3D12; Edits = @(
        @{ Old = 'std::max(bytes, std::clamp(total, kSmallestBlock, kLargestBlock))'
           New = 'std::clamp(total, kSmallestBlock, kLargestBlock)' }) },
    @{ Name = "d3d12: nenahrane meshe se pri startu neohlasi"; File = $backendD3D12; Edits = @(
        @{ Old = 'verifyD3D12(submitAndWait(), "meshe nejdou nahrat");'
           New = 'submitAndWait();' }) },
    @{ Name = "snimek: nahrani assetu se pri startu nedokonci"; File = $framePipeline; Edits = @(
        @{ Old = 'backend.uploadFinish();'
           New = '' }) },
    @{ Name = "d3d12: mesh se cte bez cekani na kopii"; File = $meshMemoryD3D12; Edits = @(
        @{ Old = 'transitionD3D12(*list, *target.buffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_GENERIC_READ);'
           New = '' }) },
    @{ Name = "d3d12: meshe v bloku se prekryvaji"; File = $meshMemoryD3D12; Edits = @(
        @{ Old = 'target.used = aligned(target.used + bytes);'
           New = '' }) },
    @{ Name = "d3d12: kazdy mesh ma vlastni blok"; File = $meshMemoryD3D12; Edits = @(
        @{ Old = 'if (last.used <= last.size && bytes <= last.size - last.used)'
           New = 'if (false)' }) },
    @{ Name = "d3d12: kopie meshu zustanou v pameti"; File = $meshMemoryD3D12; Edits = @(
        @{ Old = '            waiting = 0;
            copies.clear();'
           New = '            copies.clear();' }) },
    @{ Name = "d3d12: normaly na miste UV"; File = $meshD3D12; Edits = @(
        @{ Old = 'normals = start + normalsAt;'
           New = 'normals = start + uvsAt;' }) },
    @{ Name = "d3d12: pamet kresleni se nevraci na zacatek"; File = $memoryD3D12; Edits = @(
        @{ Old = 'current = used = 0;'
           New = 'used = 0;' }) },
    @{ Name = "d3d12: kousky pameti kresleni se prekryvaji"; File = $memoryD3D12; Edits = @(
        @{ Old = 'used += bytes;'
           New = '' }) },
    @{ Name = "d3d12: pamet kresleni bez zarovnani"; File = $memoryD3D12; Edits = @(
        @{ Old = 'bytes = (bytes + kAlign - 1) / kAlign * kAlign;'
           New = '' }) },
    @{ Name = "d3d12: hloubka jineho rozmeru se pouzije"; File = $backendD3D12; Edits = @(
        @{ Old = 't && t->isDepth() && t->descriptor.width == color.descriptor.width && t->descriptor.height == color.descriptor.height
                && t->descriptor.samples == color.descriptor.samples ? t'
           New = 't && t->isDepth() ? t' }) },
    @{ Name = "d3d12: pamet kresleni se po snimku neuvolni"; File = $backendD3D12; Edits = @(
        @{ Old = 'memory.reset();'
           New = '' }) },
    @{ Name = "d3d12: zmensene urovne se nevyrobi"; File = $mipmapsD3D12; Edits = @(
        @{ Old = 'list.Dispatch((size[0] + 7) / 8, (size[1] + 7) / 8, 1);'
           New = '' }) },
    @{ Name = "d3d12: zmensena uroven jen zcasti"; File = $mipmapsD3D12; Edits = @(
        @{ Old = '(size[0] + 7) / 8'
           New = 'size[0] / 8' }) },
    @{ Name = "d3d12: textura s prohozenou cervenou a modrou"; File = $textureD3D12; Edits = @(
        @{ Old = 'D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(2, 1, 0, 3)'
           New = 'D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING' }) },
    @{ Name = "d3d12: radky textury bez zarovnani"; File = $textureD3D12; Edits = @(
        @{ Old = 'size_t(y) * layout.Footprint.RowPitch'
           New = 'size_t(y) * source.width * sizeof(uint32_t)' }) },
    @{ Name = "d3d12: posledni uroven textury ve spatnem stavu"; File = $mipmapsD3D12; Edits = @(
        @{ Old = 'level + 1 == levels ? kWrite : kRead'
           New = 'kRead' }) },
    @{ Name = "d3d12: misto v tabulce textur se nevraci"; File = $viewsD3D12; Edits = @(
        @{ Old = '
            // misto ve vektoru uz ma, nic nealokuje
            ~Slot()
            {
                views.freeSlots.push_back(index);
            }'
           New = '            ~Slot() = default;   // misto ve vektoru uz ma, nic nealokuje' }) },
    @{ Name = "d3d12: plna tabulka textur se nepozna"; File = $viewsD3D12; Edits = @(
        @{ Old = 'throw std::runtime_error("Direct3D 12: vic textur, nez kolik jich backend unese");'
           New = 'return kNone;' }) },
    @{ Name = "d3d12: textura se nenavaze"; File = $geometryD3D12; Edits = @(
        @{ Old = '(6, views.gpu(texture)'
           New = '(6, views.gpu(ResourceViewsD3D12::kNone)' }) },
    @{ Name = "d3d12: textura se neopakuje"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'frac(uv)'
           New = 'saturate(uv)' }) },
    @{ Name = "d3d12: bilinearni shader vybira uroven"; File = $hlslMeshPixel; Edits = @(
        @{ Old = 'image.SampleLevel(level0, v.uv, 0.0)'
           New = 'image.SampleLevel(level0, v.uv, 1.0)' }) },
    @{ Name = "d3d12: ladici odstin se nepouzije"; File = $hlslMeshPixel; Edits = @(
        @{ Old = '(lit * (int3(u[6].rgb) + 1)) >> 8'
           New = 'lit' }) },
    @{ Name = "d3d12: neplatna data textury se nahraji"; File = $backendD3D12; Edits = @(
        @{ Old = '            if (!texture.isValid())
            {
                return;
            }'
           New = '' }) },
    @{ Name = "d3d12: textura jen v nejvetsi urovni"; File = $textureD3D12; Edits = @(
        @{ Old = 'levels = ripLevelCount(largest)'
           New = 'levels = 1u' }) },
    @{ Name = "d3d12: kopie textury zanikne pred provedenim"; File = $textureD3D12; Edits = @(
        @{ Old = 'commands.keep(leftovers);'
           New = '' }) },
    @{ Name = "d3d12 nahravac: zkopiruje se jen prvni cast"; File = $textureD3D12; Edits = @(
        @{ Old = 'while (pixels->fillNext());'
           New = 'while (false);' }) },
    @{ Name = "d3d12 nahravac: vsechny casti na zacatek textury"; File = $textureD3D12; Edits = @(
        @{ Old = 'CopyTextureRegion(&to, 0, firstRow, 0'
           New = 'CopyTextureRegion(&to, 0, 0, 0' }) },
    @{ Name = "d3d12 nahravac: zmensene urovne se karte nepredaji"; File = $textureD3D12; Edits = @(
        @{ Old = '                while (pixels->fillNext());
            }
            verifyD3D12(commands.submitAndWait(), what);'
           New = '                while (pixels->fillNext());
            }' }) },
    @{ Name = "d3d12 nahravac: textura zustane ve stavu pro zapis"; File = $textureD3D12; Edits = @(
        @{ Old = 'D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON'
           New = 'D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COPY_DEST' }) },
    @{ Name = "d3d12 nahravac: vsechny urovne do nejvetsi"; File = $textureD3D12; Edits = @(
        @{ Old = 'to.SubresourceIndex = source.level;'
           New = '' }) },
    @{ Name = "d3d12 nahravac: uroven z okraje tabulky misto z uhlopricky"; File = $textureD3D12; Edits = @(
        @{ Old = 'size_t(v) * levels.levelsU + u]'
           New = 'u]' }) },
    @{ Name = "d3d12 nahravac: chybejici urovne se nepoznaji"; File = $textureD3D12; Edits = @(
        @{ Old = 'if (prepared.levels.empty())'
           New = 'if (false)' }) },
    @{ Name = "d3d12 nahravani: kazdy nahravac ma svou frontu"; File = $uploadQueueD3D12; Edits = @(
        @{ Old = 'last = shared;'
           New = '' }) },
    @{ Name = "d3d12 nahravani: fronta umi i pocitat"; File = $uploadQueueD3D12; Edits = @(
        @{ Old = 'D3D12_COMMAND_LIST_TYPE_COPY'
           New = 'D3D12_COMMAND_LIST_TYPE_COMPUTE' }) },
    @{ Name = "d3d12 fronta: karta, ktera neodpovida, se neprohlasi za ztracenou"; File = $queueD3D12; Edits = @(
        @{ Old = 'device->RemoveDevice();'
           New = '' }) },
    @{ Name = "d3d12: uvolnena textura zanikne pred kreslenim"; File = $backendD3D12; Edits = @(
        @{ Old = 'commands.keep(std::move(texture->image));'
           New = 'texture->image.reset();' }) },
    @{ Name = "d3d12: uvolneny target zanikne pred kreslenim"; File = $backendD3D12; Edits = @(
        @{ Old = '                submitAndWait();
                targets.remove(t);'
           New = '                targets.remove(t);' }) },
    @{ Name = "d3d12: fronta nic nepusti"; File = $queueD3D12; Edits = @(
        @{ Old = '            if (isIdle())
            {
                kept.clear();
            }'
           New = '' }) },
    @{ Name = "d3d12: cte se textura, do ktere se kresli"; File = $backendD3D12; Edits = @(
        @{ Old = 'if (from == color)'
           New = 'if (false)' }) },
    @{ Name = "d3d12: zachyceni do jineho rozmeru"; File = $backendD3D12; Edits = @(
        @{ Old = '            if (d.width != destination->descriptor.width || d.height != destination->descriptor.height)
            {
                return;
            }'
           New = '' }) },
    @{ Name = "d3d12: dynamicka textura zacina prazdna"; File = $backendD3D12; Edits = @(
        @{ Old = 'pixels.record(*list, *t.texture.Get());'
           New = '' }) },
    @{ Name = "d3d12: streamovane pixely se nepredaji"; File = $backendD3D12; Edits = @(
        @{ Old = '            if (retired)
            {
                *retired = std::move(texture);
            }'
           New = '' }) },
    @{ Name = "d3d12: hloubka jako seda obracene"; File = $hlslDepthGray; Edits = @(
        @{ Old = 'saturate(1.0 - depth'
           New = 'saturate(depth' }) },
    @{ Name = "d3d12: zmena meshe prepise nakreslene"; File = $meshD3D12; Edits = @(
        @{ Old = 'commands.keep(old);'
           New = '' }) },
    @{ Name = "d3d12: mesh s jinym poctem vrcholu se zmeni"; File = $meshD3D12; Edits = @(
        @{ Old = '            if (vertexCount == 0 || mesh.positions.size() != vertexCount)
            {
                return;
            }'
           New = '' }) },
    @{ Name = "d3d12: zmena meshe bez normal"; File = $meshD3D12; Edits = @(
        @{ Old = 'replace(device, commands, newNormals, normals, mesh.normals);
            }
            if (colors && mesh.colors.size() == vertexCount)
            {
                replace(device, commands, newColors, colors, mesh.colors);'
           New = 'if (colors && mesh.colors.size() == vertexCount)
                {
                    replace(device, commands, newColors, colors, mesh.colors);
                }' }) },
    @{ Name = "d3d12: statistika pocita i trojuhelniky mimo zaber"; File = $hlslCount; Edits = @(
        @{ Old = '(a & b & c) == 0u && '
           New = '' }) },
    @{ Name = "d3d12: statistika pocita dalsi skupinu"; File = $hlslCount; Edits = @(
        @{ Old = '    if (first >= indexCount)
    {
        return;
    }'
           New = '' }) },
    @{ Name = "d3d12: statistika vydava soucet od zacatku"; File = $counterD3D12; Edits = @(
        @{ Old = 'std::exchange(lastTotal, now)'
           New = 'lastTotal' }) },
    @{ Name = "d3d12: odeslane trojuhelniky bez instanci"; File = $counterD3D12; Edits = @(
        @{ Old = 'uint64_t(triangles) * count'
           New = 'uint64_t(triangles)' }) },
    @{ Name = "d3d12: po statistice se kresli jeji pipeline"; File = $geometryD3D12; Edits = @(
        @{ Old = '                    list.SetPipelineState(&state);
'
           New = '' }) },
    @{ Name = "d3d12: zapnuti statistiky nezahodi stare"; File = $backendD3D12; Edits = @(
        @{ Old = 'counter.take(commands);   // zahodit'
           New = '' }) },
    @{ Name = "d3d12: uvolnena textura si pamatuje target"; File = $backendD3D12; Edits = @(
        @{ Old = 'std::exchange(texture->target, TARGET_INVALID)'
           New = 'texture->target' }) },
    @{ Name = "d3d12: statistika se cte pred dokoncenim"; File = $backendD3D12; Edits = @(
        @{ Old = '            if (counter.recorded())
            {
                submitAndWait();   // po finishFrame uz neni na co cekat
            }'
           New = '               // po finishFrame uz neni na co cekat' }) },
    @{ Name = "d3d12: vyslovne Direct3D 12 pusti DIB"; File = $backendChoice; Edits = @(
        @{ Old = 'return detail::requestedBackend(BackendKind::D3D12,'
           New = 'return detail::requestedBackend(BackendKind::DIB,' }) },
    @{ Name = "d3d12: volba se neulozi do ini"; File = $appConfig; Edits = @(
        @{ Old = 'case Request::D3D12:  return "d3d12";'
           New = '' }) },
    @{ Name = "vlakno: selhani vzniku objektu se neohlasi"; File = $ownedThread; Edits = @(
        @{ Old = 'readyPromise.set_exception(std::current_exception());'
           New = 'readyPromise.set_value();' }) },

    @{ Name = "vlakno: selhani tela se neohlasi"; File = $ownedThread; Edits = @(
        @{ Old = 'runFailed.store(true, std::memory_order_release);'
           New = '' }) },

    @{ Name = "vlakno: vyjimka z tela se neuschova"; File = $ownedThread; Edits = @(
        @{ Old = 'error = std::current_exception();'
           New = '' }) },

    @{ Name = "vlakno: rethrowIfFailed nic nevyhodi"; File = $ownedThread; Edits = @(
        @{ Old = '            if (error)
            {
                std::rethrow_exception(error);
            }'
           New = '' }) },

    @{ Name = "vlakno: stopAndJoin telo nezastavi"; File = $ownedThread; Edits = @(
        @{ Old = 'requestStop();'
           New = '' }) },

    @{ Name = "vlakno: konec vlakna se neohlasi"; File = $ownedThread; Edits = @(
        @{ Old = '
                      ~AtExit()
                      {
                          finished();
                      }'
           New = '                      ~AtExit() { }' }) },

    @{ Name = "logika: mys se pred krokem nezmrazi"; File = $logicPipeline; Edits = @(
        @{ Old = 'input.mouse.update();'
           New = '' }) },

    @{ Name = "tlacitka: kratky stisk mezi kroky se ztrati"; File = $buttonStates; Edits = @(
        @{ Old = '            if (isDown)
            {
                m_pressedSinceUpdate[index].store(true, std::memory_order_release);
            }'
           New = '' }) },

    @{ Name = "tlacitka: kratky stisk zustane drzeny navzdy"; File = $buttonStates; Edits = @(
        @{ Old = 'm_pressedSinceUpdate[i].exchange(false, std::memory_order_acq_rel)'
           New = 'm_pressedSinceUpdate[i].load(std::memory_order_acquire)' }) },

    @{ Name = "tlacitka: drzene tlacitko se po jednom kroku pusti"; File = $buttonStates; Edits = @(
        @{ Old = 'm_current[i] = (down || pressed) && !m_hidden[i];'
           New = 'm_current[i] = pressed && !m_hidden[i];' }) },

    @{ Name = "tlacitka: releaseAll nepusti drzena tlacitka"; File = $buttonStates; Edits = @(
        @{ Old = '            for (auto& button : m_raw)
            {
                button.store(false, std::memory_order_release);
            }'
           New = '' }) },

    @{ Name = "tlacitka: update neposune predchozi stav (zadne hrany)"; File = $buttonStates; Edits = @(
        @{ Old = 'm_previous = m_current;'
           New = '' }) },

    @{ Name = "klavesnice: wasPressed hlasi i drzenou klavesu"; File = $keyboard; Edits = @(
        @{ Old = 'return m_keys.wasPressed(static_cast<size_t>(key));'
           New = 'return m_keys.isDown(static_cast<size_t>(key));' }) },

    @{ Name = "klavesnice: releaseAll klavesy nepusti"; File = $keyboard; Edits = @(
        @{ Old = 'm_keys.releaseAll();'
           New = '' }) },

    @{ Name = "mys: posun se nepocita od predchoziho kroku"; File = $mouse; Edits = @(
        @{ Old = 'm_previousX = m_x;
            m_previousY = m_y;
            m_x = x;'
           New = 'm_previousY = m_y;
            m_x = x;' }) },

    @{ Name = "mys: poloha ztraci znamenko"; File = $mouse; Edits = @(
        @{ Old = 'x = static_cast<int32_t>(static_cast<uint32_t>(packed >> 32));'
           New = 'x = static_cast<int>(static_cast<uint16_t>(packed >> 32));' }) },

    @{ Name = "mys: svisla poloha se bere z vodorovne"; File = $mouse; Edits = @(
        @{ Old = 'y = static_cast<int32_t>(static_cast<uint32_t>(packed));'
           New = 'y = static_cast<int32_t>(static_cast<uint32_t>(packed >> 32));' }) },

    @{ Name = "mys: prvni ohlasena poloha se pocita jako posun"; File = $mouse; Edits = @(
        @{ Old = 'if (!m_positionKnown)'
           New = 'if (false)' }) },

    @{ Name = "mys: tlacitka se v kroku nezmrazi"; File = $mouse; Edits = @(
        @{ Old = 'm_buttons.update();'
           New = '' }) },

    @{ Name = "mys: releaseAll tlacitka nepusti"; File = $mouse; Edits = @(
        @{ Old = 'm_buttons.releaseAll();'
           New = '' }) },

    @{ Name = "mys: svisly posun se nepocita od predchoziho kroku"; File = $mouse; Edits = @(
        @{ Old = 'm_previousY = m_y;
            m_x = x;'
           New = 'm_x = x;' }) },

    # nacitani ze souboru (Registr-5), zamek kurzoru (Test-14), diakritika v hlasenich (Chyba-25)
    @{ Name = "nacitani dopredu: hotova data se nepouziji"; File = $assetLoader; Edits = @(
        @{ Old = 'if (found == ready.end())'
           New = 'if (true)' }) },
    @{ Name = "nacitani dopredu: hotova data se vydaji dvakrat"; File = $assetLoader; Edits = @(
        @{ Old = 'ready.erase(found);'
           New = '' }) },
    @{ Name = "nacitani dopredu: vadny soubor start zastavi"; File = $assetLoader; Edits = @(
        @{ Old = 'catch (const std::exception&)'
           New = 'catch (const std::logic_error&)' }) },
    @{ Name = "nacitani dopredu: cte i zaregistrovane"; File = $assetLoader; Edits = @(
        @{ Old = 'if (!known.contains(path) && !ready.contains(text))'
           New = 'if (!ready.contains(text))' }) },
    @{ Name = "nacitani dopredu: data jineho souboru"; File = $assetLoader; Edits = @(
        @{ Old = 'ready.emplace(paths[i], std::move(*read[i]));'
           New = 'ready.emplace(paths[paths.size() - 1 - i], std::move(*read[i]));' }) },
    @{ Name = "nacitani: znacka slozky se nehlida"; File = $assetLoader; Edits = @(
        @{ Old = 'is_regular_file(candidate / markerPath, ignored)'
           New = 'is_directory(candidate, ignored)' }) },

    @{ Name = "nacitani: hleda se jen v prvni slozce"; File = $assetLoader; Edits = @(
        @{ Old = 'for (const auto& base : m_searchDirectories)
                {
                    candidates.push_back(base / wanted);
                }'
           New = 'candidates.push_back(m_searchDirectories.front() / wanted);' }) },

    @{ Name = "nacitani: hlaska nerekne, kde se hledalo"; File = $assetLoader; Edits = @(
        @{ Old = 'searched += "\n  " + text;'
           New = '' }) },

    @{ Name = "nacitani: slozky nad exe se neprohledaji"; File = $assetLoader; Edits = @(
        @{ Old = 'level < 4 &&'
           New = 'level < 1 &&' }) },

    @{ Name = "nacitani: slozka nad pracovni se neprohleda"; File = $assetLoader; Edits = @(
        @{ Old = 'add(workingDirectory.parent_path());'
           New = '' }) },

    @{ Name = "nacitani: exists prijme i slozku"; File = $assetLoader; Edits = @(
        @{ Old = 'return std::filesystem::is_regular_file(resolve(file), ignored);'
           New = 'return std::filesystem::exists(resolve(file), ignored);' }) },

    @{ Name = "nacitani: tentyz soubor se nacte pokazde"; File = $assetLoader; Edits = @(
        @{ Old = '            if (isValid(handle))
            {
                cache.insert_or_assign(path, handle);
            }'
           New = '' }) },

    @{ Name = "nacitani: jinak zapsana cesta je jiny soubor"; File = $assetLoader; Edits = @(
        @{ Old = 'return (m_root / Core::pathFromUtf8(file)).lexically_normal();'
           New = 'return m_root / Core::pathFromUtf8(file);' }) },

    @{ Name = "nacitani: koren se nepouzije"; File = $assetLoader; Edits = @(
        @{ Old = 'm_root = Core::pathFromUtf8(findDirectory(directory, marker));'
           New = '(void)findDirectory(directory, marker);' }) },

    @{ Name = "demo: koule ze sceny nemaji hladke osvetleni"; File = $demoGame; Edits = @(
        @{ Old = 'instance.material = smoothMaterial;'
           New = '' }) },

    @{ Name = "rozhlizeni: zamkne i bez zapnuti"; File = $mouseLook; Edits = @(
        @{ Old = 'if (!m_enabled || m_locked)'
           New = 'if (m_locked)' }) },

    @{ Name = "rozhlizeni: kazde kliknuti se hre ztrati"; File = $mouseLook; Edits = @(
        @{ Old = 'if (!m_enabled || m_locked)'
           New = 'if (!m_enabled)' }) },

    @{ Name = "rozhlizeni: hra dostane opakovani a pusteni ESC"; File = $mouseLook; Edits = @(
        @{ Old = '                m_swallowing = true;'
           New = '' }) },

    @{ Name = "rozhlizeni: ESC se polyka i po pusteni"; File = $mouseLook; Edits = @(
        @{ Old = '            if (!down)
            {
                m_swallowing = false;
            }'
           New = '' }) },

    @{ Name = "rozhlizeni: po ztrate fokusu se polkne pristi ESC"; File = $mouseLook; Edits = @(
        @{ Old = '            m_swallowing = false;
            return release();'
           New = '            return release();' }) },

    @{ Name = "rozhlizeni: ESC hru ukonci misto pusteni kurzoru"; File = $mouseLook; Edits = @(
        @{ Old = 'if (down && m_locked)'
           New = 'if (!down && m_locked)' }) },

    @{ Name = "zapisovac: konzole dostane bajty UTF-8"; File = $logConsole; Edits = @(
        @{ Old = 'if (WriteConsoleW(handle, wide, length, &written, nullptr))
            {
                return;
            }'
           New = '(void)wide;
            (void)length;
            (void)written;' }) },

    @{ Name = "zapisovac: radek se prevadi z ANSI"; File = $logConsole; Edits = @(
        @{ Old = 'CP_UTF8, 0, line.data()'
           New = 'CP_ACP, 0, line.data()' }) },

    @{ Name = "zapisovac: vlakno se nepripravi (priorita)"; File = $logWriter; Edits = @(
        @{ Old = 'try
            {
                if (m_onThreadStart)
                {
                    m_onThreadStart();
                }
            }'
           New = 'try {  }' }) },

    @{ Name = "radek: orez vynecha i dokonceny znak UTF-8"; File = $logWriter; Edits = @(
        @{ Old = 'return expected > length - start ? start : length;'
           New = 'return expected >= length - start ? start : length;' }) },

    @{ Name = "radek: orez rozsekne znak UTF-8"; File = $logWriter; Edits = @(
        @{ Old = '        if (record.truncated)
        {
            textLength = completeUtf8Length(record.text, textLength);
        }'
           New = '' }) },

    # rozhlizeni mysi a kolecko (Funkce-14)
    @{ Name = "mys: relativni pohyb se mezi kroky nenuluje"; File = $mouse; Edits = @(
        @{ Old = 'm_motionX = m_rawMotionX.exchange(0, std::memory_order_relaxed);'
           New = 'm_motionX = m_rawMotionX.load(std::memory_order_relaxed);' }) },

    @{ Name = "mys: relativni pohyb bere jen posledni hlaseni"; File = $mouse; Edits = @(
        @{ Old = 'm_rawMotionX.fetch_add(dx, std::memory_order_relaxed);'
           New = 'm_rawMotionX.store(dx, std::memory_order_relaxed);' }) },

    @{ Name = "mys: svisly relativni pohyb se bere z vodorovneho"; File = $mouse; Edits = @(
        @{ Old = 'm_rawMotionY.fetch_add(dy, std::memory_order_relaxed);'
           New = 'm_rawMotionY.fetch_add(dx, std::memory_order_relaxed);' }) },

    @{ Name = "mys: kolecko se neprevadi na zarazky"; File = $mouse; Edits = @(
        @{ Old = 'exchange(0, std::memory_order_relaxed)) / kWheelDelta;'
           New = 'exchange(0, std::memory_order_relaxed));' }) },

    @{ Name = "mys: zamceni se v kroku nezmrazi"; File = $mouse; Edits = @(
        @{ Old = 'm_locked = m_rawLocked.load(std::memory_order_acquire);'
           New = '' }) },

    # hladke osvetleni (Funkce-1) a vertex shadery (Funkce-22)
    @{ Name = "normaly: plochy se neprumeruji podle uhlu"; File = $meshModifier; Edits = @(
        @{ Old = 'sum.x += n.x * corners.angle[other];'
           New = 'sum.x += n.x;' },
        @{ Old = 'sum.y += n.y * corners.angle[other];'
           New = 'sum.y += n.y;' },
        @{ Old = 'sum.z += n.z * corners.angle[other];'
           New = 'sum.z += n.z;' }) },
    @{ Name = "normaly: ostra hrana se vyhladi"; File = $meshModifier; Edits = @(
        @{ Old = '                if (dot(own, n) < minCosine)
                {
                    continue;
                }'
           New = '' }) },
    @{ Name = "normaly: zdvojeny vrchol ztrati UV"; File = $meshModifier; Edits = @(
        @{ Old = '{ u, v }'
           New = '{ 0.0f * u, 0.0f * v }' }) },
    @{ Name = "normaly: sev koule se nespoji"; File = $meshModifier; Edits = @(
        @{ Old = 'return other;'
           New = 'continue;' }) },
    @{ Name = "normaly: transformace meshe je neotoci spravne pri nestejnem meritku"; File = $mesh; Edits = @(
        @{ Old = 'const float x = dotWithCross(row1, row2, normal);'
           New = 'const float x = row0.x * normal[0] + row0.y * normal[1] + row0.z * normal[2];' },
        @{ Old = 'const float y = dotWithCross(row2, row0, normal);'
           New = 'const float y = row1.x * normal[0] + row1.y * normal[1] + row1.z * normal[2];' },
        @{ Old = 'const float z = dotWithCross(row0, row1, normal);'
           New = 'const float z = row2.x * normal[0] + row2.y * normal[1] + row2.z * normal[2];' }) },
    @{ Name = "normaly: flipFaces je neotoci"; File = $mesh; Edits = @(
        @{ Old = '        for (float& n : normals)
        {
            n = -n;
        }'
           New = '' }) },
    @{ Name = "normaly: isValid delku nehlida"; File = $mesh; Edits = @(
        @{ Old = '        if (!normals.empty() && normals.size() != positions.size() * 3)
        {
            return false;
        }'
           New = '' }) },
    @{ Name = "normaly: posun v ulozeni v poctu floatu"; File = $meshResidency; Edits = @(
        @{ Old = 'static_cast<uint32_t>(normalData.size() / 3)'
           New = 'static_cast<uint32_t>(normalData.size())' }) },
    @{ Name = "normaly: update je neprepise"; File = $meshResidency; Edits = @(
        @{ Old = 'if (hasNormals(mesh) && range->normalOffset != MeshRange::kNoNormals)'
           New = 'if (false)' }) },
    @{ Name = "normaly: orez je zahodi"; File = $clip; Edits = @(
        @{ Old = 'r.nz = a.nz + (b.nz - a.nz) * t;'
           New = 'r.nz = 0.0f;' }) },
    @{ Name = "hladke osvetleni: bez perspektivni korekce"; File = $smoothLambert; Edits = @(
        @{ Old = 'n[v][c] = own[c] * invW[v];'
           New = 'n[v][c] = own[c];' }) },
    @{ Name = "hladke osvetleni: normala se nenormuje na pixel"; File = $smoothLambert; Edits = @(
        @{ Old = ' / sqrtf(length2);'
           New = ';' }) },
    @{ Name = "hladke osvetleni: vrchol s nulovou normalou je tmavy"; File = $smoothLambert; Edits = @(
        @{ Old = '                if (own[0] == 0.0f && own[1] == 0.0f && own[2] == 0.0f)
                {
                    own = flat;
                }'
           New = '' }) },
    @{ Name = "hladke osvetleni: zmena dolu a doprava prohozena"; File = $smoothLambert; Edits = @(
        @{ Old = 'ctx.dxX = x.dx;
            ctx.dxY = y.dx;
            ctx.dxZ = z.dx;'
           New = 'ctx.dxX = x.dy;
            ctx.dxY = y.dy;
            ctx.dxZ = z.dy;' }) },
    @{ Name = "vertex shader: normala matici modelu misto kofaktoru"; File = $vertexNormal; Edits = @(
        @{ Old = 'if (!(length2 > 0.0f))
        {
            return { 0.0f, 0.0f, 0.0f };'
           New = 'if (length2 > 0.0f)
        {
            const float a = m[0] * n.x + m[1] * n.y + m[2] * n.z, b = m[4] * n.x + m[5] * n.y + m[6] * n.z, c = m[8] * n.x + m[9] * n.y + m[10] * n.z, i = 1.0f / sqrtf(a * a + b * b + c * c);
            return { a * i, b * i, c * i };' }) },
    @{ Name = "vertex shader: orez pocita polohu vychozim shaderem"; File = $geometryDib; Edits = @(
        @{ Old = 'out.vertex.positions(in.from(idx[k]), 1, &cp);'
           New = 'cp = Assets::VertexTransform::position(in.at(idx[k]), out.vertex.uniforms, {});' }) },
    @{ Name = "vertex shader: zakriveni neposune polohu pro normaly"; File = $vertexEarth; Edits = @(
        @{ Old = 'out.viewY -= b.upY * d;'
           New = '' }) },
    @{ Name = "vertex shader: zakriveni neposune hloubku"; File = $vertexEarth; Edits = @(
        @{ Old = 'out.clipZ -= b.clipUpZ * d;'
           New = '' }) },
    @{ Name = "zakriveni: vzdalenost i s vyskou"; File = $vertexEarth; Edits = @(
        @{ Old = 'z * z - height * height);'
           New = 'z * z);' }) },
    @{ Name = "zakriveni: smer nahoru v prostoru kamery misto sveta"; File = $vertexEarth; Edits = @(
        @{ Old = 'const Vec4 up = view * Vec4(0.0f, 1.0f, 0.0f, 0.0f);'
           New = 'const Vec4 up(0.0f, 1.0f, 0.0f, 0.0f);' }) },
    @{ Name = "zakriveni: refrakce opacne"; File = $vertexEarth; Edits = @(
        @{ Old = '(1.0f - k) / (2.0f * radius)'
           New = '(1.0f + k) / (2.0f * radius)' }) },
    @{ Name = "zakriveni: prehrani command ignoruje"; File = $submit; Edits = @(
        @{ Old = 'r.drawingState.setVertexParams(c.vertexParams.shader, c.vertexParams.data);'
           New = '' }) },
    @{ Name = "zakriveni: vertex shader materialu se nenastavi"; File = $submit; Edits = @(
        @{ Old = 'drawingState.vertexShader = material.vertexShader;'
           New = '' }) },
    @{ Name = "zakriveni: odrezani o poklesu nevi"; File = $submit; Edits = @(
        @{ Old = 'rule(!shader.moves ? Rule::Plain :'
           New = 'rule(shader.moves ? Rule::Plain :' }) },
    @{ Name = "zakriveni: bunky sady o poklesu nevedi"; File = $submit; Edits = @(
        @{ Old = 'const Culling cells(drawingState, *shader);'
           New = 'const Culling cells(drawingState, Assets::kVertexProgram<Assets::VertexTransform>); (void)shader;' }) },
    @{ Name = "zakriveni: odrezani neodreze nic"; File = $submit; Edits = @(
        @{ Old = 'return Geometry::boundsOutsideClip(viewProjection * model, view * model, bounds, sweep());'
           New = 'return false;' }) },
    @{ Name = "zakriveni: pokles jen podle posledniho rohu obalky"; File = $vertexEarth; Edits = @(
        @{ Old = 'if (d > most)'
           New = 'if (i == 7)' }) },
    @{ Name = "material: chybejici vertex shader projde"; File = $resources; Edits = @(
        @{ Old = '&& material.vertexShader != nullptr;'
           New = '&& true;' }) },
    @{ Name = "zakriveni: pokles jen podle prvniho rohu obalky"; File = $vertexEarth; Edits = @(
        @{ Old = 'if (d > most)'
           New = 'if (i == 0)' }) },
    @{ Name = "zakriveni: objekty sady se rezou bez poklesu"; File = $submit; Edits = @(
        @{ Old = 'const Culling culling(drawingState, *material.vertexShader);
                    // kdy'
           New = 'const Culling culling(drawingState, Assets::kVertexProgram<Assets::VertexTransform>);
                    // kdy' }) },
    @{ Name = "normaly: rohy trojuhelniku prohozene"; File = $geometryDib; Edits = @(
        @{ Old = 'out.viewNormals[3 * corner[k / 3] + k % 3]'
           New = 'out.viewNormals[3 * corner[2 - k / 3] + k % 3]' }) },
    @{ Name = "vertex shader: zakriveni neposune w"; File = $vertexEarth; Edits = @(
        @{ Old = 'out.clipW -= b.clipUpW * d;'
           New = '' }) },
    @{ Name = "zakriveni: polomer 0 neni rovna zem"; File = $vertexEarth; Edits = @(
        @{ Old = 'std::isfinite(bend) ? bend : 0.0f'
           New = 'bend' }) },
    @{ Name = "vertex shader: material ukaze jen vychozi polohy"; File = $geometryDib; Edits = @(
        @{ Old = 'vertex.positions(in.from(vi), '
           New = 'vertex.positions(in, ' }) },
    @{ Name = "vertex shader: posledni usek vrcholu se nespocita"; File = $geometryDib; Edits = @(
        @{ Old = '(std::min)(kChunk, mesh.vertexCount - vi)'
           New = '(mesh.vertexCount - vi < kChunk && vi ? size_t(0) : (std::min)(kChunk, mesh.vertexCount - vi))' }) },
    @{ Name = "parametry shaderu: dostane je i jiny shader"; File = $drawingState; Edits = @(
        @{ Old = '&shader == vertexParamsOf ? vertexParams : nullptr'
           New = 'vertexParamsOf ? vertexParams : nullptr' }) },
    @{ Name = "parametry shaderu: prepare dostane vychozi"; File = $vertexProgram; Edits = @(
        @{ Old = '            if (params)
            {
                std::memcpy(&typedParams, params, sizeof(typedParams));
            }'
           New = '' }) },
    @{ Name = "odrezani: shader bez sweep se bere jako nehybny"; File = $submit; Edits = @(
        @{ Old = 'shader.sweep ? Rule::Moved : Rule::Never'
           New = 'shader.sweep ? Rule::Moved : Rule::Plain' }) },
    @{ Name = "odrezani: ve smisene sade rozhodne posledni shader"; File = $submit; Edits = @(
        @{ Old = 'visible[c] = visible[c] || !cells'
           New = 'visible[c] = !cells' }) },
    @{ Name = "mlha: pokles zeme se z prikazu ztrati"; File = $submit; Edits = @(
        @{ Old = 'r.drawingState.fogGroundBend = c.fog.groundBend;'
           New = '' }) },
    @{ Name = "nahrani: vertex shadery se neohlasi"; File = $framePipeline; Edits = @(
        @{ Old = 'resources.materialForEach([&](const Assets::Material& m) { backend.vertexShaderRegister(*m.vertexShader); });'
           New = '' }) },
    @{ Name = "opengl: vertex shader bez GLSL projde"; File = $geometryGl; Edits = @(
        @{ Old = 'if (!shader.glsl)'
           New = 'if (false)' }) },
    @{ Name = "opengl: kazde ohlaseni prelozi program znovu"; File = $vertexProgramsGl; Edits = @(
        @{ Old = '            if (find(shader) != 0)
            {
                return;
            }'
           New = '' }) },
    @{ Name = "opengl: programy vertex shaderu nezaniknou"; File = $vertexProgramsGl; Edits = @(
        @{ Old = '
        ~VertexProgramsGL()
        {
            for (const Entry& e : entries)
            {
                api.DeleteProgram(e.program);
            }
        }
'
           New = '        ~VertexProgramsGL() {}' }) },
    @{ Name = "zakriveni: zaporny pokles projde"; File = $vertexEarth; Edits = @(
        @{ Old = 'params.bend > 0.0f ? params.bend : 0.0f'
           New = 'params.bend' }) },
    @{ Name = "opengl: neohlaseny shader se hlasi porad"; File = $geometryGl; Edits = @(
        @{ Old = 'missingShaderReported = true;'
           New = '' }) },
    @{ Name = "opengl: neohlasenym shaderem se kresli"; File = $geometryGl; Edits = @(
        @{ Old = 'if (meshProgram == 0) [[unlikely]]'
           New = 'if (false)' }) },
    @{ Name = "opengl: statistika pocita vychozim shaderem"; File = $counterGl; Edits = @(
        @{ Old = 'program = programs.find(shader);'
           New = 'program = programs.find(Assets::kVertexProgram<Assets::VertexTransform>); (void)shader;' }) },
    # mlha (Funkce-25)
    @{ Name = "mlha: hloubka misto skutecne vzdalenosti"; File = $fog; Edits = @(
        @{ Old = 'fog.density * w * sqrtf(ray2)'
           New = 'fog.density * w' }) },
    @{ Name = "mlha: hustota podle vysky jen v miste kamery"; File = $fog; Edits = @(
        @{ Old = '(fog.cameraExp - pointExp) / step'
           New = 'fog.cameraExp' }) },
    @{ Name = "mlha: skoro vodorovny paprsek deli nulou"; File = $fog; Edits = @(
        @{ Old = '(step > -0.02f && step < 0.02f)'
           New = '(false)' }) },
    @{ Name = "mlha: hluboko pod zakladnou zmizi"; File = $fog; Edits = @(
        @{ Old = 'const float step = pointLevel - fogLevel(fog.cameraLevel);'
           New = 'const float step = rise * fog.invFalloff;' }) },
    @{ Name = "mlha: exponent se neorizne"; File = $fog; Edits = @(
        @{ Old = 'return level > -60.0f ? level : -60.0f;'
           New = 'return level;' }) },
    @{ Name = "mlha: vyska se zakrivenim od roviny"; File = $fog; Edits = @(
        @{ Old = 'rise += fog.groundBend * (w * w * ray2 - rise * rise);'
           New = '' }) },
    @{ Name = "mlha: pokles zeme se nepreda"; File = $drawingState; Edits = @(
        @{ Old = 'f.groundBend = fogGroundBend;'
           New = '' }) },
    @{ Name = "mlha: nebere posun viewportu"; File = $drawingState; Edits = @(
        @{ Old = '(0.5f - float(viewport.x)) * dx'
           New = '0.5f * dx' }) },
    @{ Name = "mlha: nebere posunuty stred projekce"; File = $drawingState; Edits = @(
        @{ Old = ' + projection.at(1, 2)) /'
           New = ') /' }) },
    @{ Name = "mlha: vyska kamery bez pohledu"; File = $drawingState; Edits = @(
        @{ Old = 'f.cameraLevel = (cameraHeight - fogBase)'
           New = 'f.cameraLevel = (0.0f - fogBase)' }) },
    @{ Name = "mlha: smer nahoru z radku misto sloupce"; File = $drawingState; Edits = @(
        @{ Old = 'upZ = view.at(2, 1);'
           New = 'upZ = view.at(1, 2);' }) },
    @{ Name = "mlha: prepise alfu povrchu"; File = $fogged; Edits = @(
        @{ Old = '(surface & 0xFF000000u) | (mixed & 0x00FFFFFFu)'
           New = '(mixed & 0x00FFFFFFu)' }) },
    @{ Name = "mlha: barvy prohozene"; File = $fogged; Edits = @(
        @{ Old = 'lerpARGB(surface, uni.fog.color, weight)'
           New = 'lerpARGB(uni.fog.color, surface, weight)' }) },
    @{ Name = "mlha: shader s mlhou se nevybere"; File = $geometryDib; Edits = @(
        @{ Old = 'RasterizerDIB::fragmentFunction(drawingState.fragmentShader, fogEnabled(uniforms.fog),'
           New = 'RasterizerDIB::fragmentFunction(drawingState.fragmentShader, false,' }) },
    @{ Name = "mlha: neplatna hustota projde"; File = $drawCommand; Edits = @(
        @{ Old = 'const bool valid = density > 0.0f && std::isfinite(density);'
           New = 'const bool valid = true;' }) },
    @{ Name = "mlha: neplatny falloff projde"; File = $drawCommand; Edits = @(
        @{ Old = 'const bool valid = falloff > 0.0f && std::isfinite(falloff) && std::isfinite(base) && std::isfinite(groundBend);'
           New = 'const bool valid = true;' }) },
    @{ Name = "mlha: prehrani zapomene falloff"; File = $submit; Edits = @(
        @{ Old = 'r.drawingState.fogFalloff = c.fog.falloff;'
           New = '' }) },
    @{ Name = "mlha: demo ma jinou barvu mlhy nez pozadi"; File = $demoGame; Edits = @(
        @{ Old = 'out.setFog(Color::Grayscale(clearGray), fogDensity);'
           New = 'out.setFog(Color::Grayscale(1.0f), fogDensity);' }) },
    @{ Name = "mlha: obal se vola i bez mlhy"; File = $fog; Edits = @(
        @{ Old = 'return fog.density > 0.0f;'
           New = 'return true;' }) },
    @{ Name = "mlha: naklon kamery do strany nema vliv na vysku"; File = $drawingState; Edits = @(
        @{ Old = 'f.riseDX = upX * f.rayDX;'
           New = 'f.riseDX = 0.0f;' }) },
    @{ Name = "mlha: vyska kamery bez naklonu do strany"; File = $drawingState; Edits = @(
        @{ Old = '-(upX * view.at(0, 3) + '
           New = '-(' }) },
    @{ Name = "mlha: skoro stejne vysky jen podle kamery"; File = $fog; Edits = @(
        @{ Old = '0.5f * (fog.cameraExp + pointExp)'
           New = '0.5f * fog.cameraExp' }) },
    @{ Name = "mlha: klavesa F v demu prepina i pri drzeni"; File = $demoGame; Edits = @(
        @{ Old = 'wasPressed(KeyMap::KEY_F)'
           New = 'isDown(KeyMap::KEY_F)' }) },
    @{ Name = "mlha: demo zapomene druh pri startu"; File = $demoGame; Edits = @(
        @{ Old = 'scene.fog = fogAtStart;'
           New = '' }) },
    # svetlo ve svete (SetLight, Funkce-17)
    @{ Name = "svetlo: prehrani SetLight ignoruje"; File = $submit; Edits = @(
        @{ Old = 'r.drawingState.lightY = c.light.y;'
           New = '' }) },

    @{ Name = "svetlo: draw list prohodi slozky smeru"; File = $drawCommand; Edits = @(
        @{ Old = 'c->light = { towardLight.x, towardLight.y, towardLight.z, diffuse, ambient };'
           New = 'c->light = { towardLight.x, towardLight.z, towardLight.y, diffuse, ambient };' }) },

    @{ Name = "svetlo: smer se neotoci do view space"; File = $drawingState; Edits = @(
        @{ Old = 'const Vec4 v = view * Vec4(lightX, lightY, lightZ, 0.0f);'
           New = 'const Vec4 v = Vec4(lightX, lightY, lightZ, 0.0f);' }) },

    @{ Name = "svetlo: posun kamery meni smer svetla"; File = $drawingState; Edits = @(
        @{ Old = 'const Vec4 v = view * Vec4(lightX, lightY, lightZ, 0.0f);'
           New = 'const Vec4 v = view * Vec4(lightX, lightY, lightZ, 1.0f);' }) },

    @{ Name = "svetlo: smer se nenormalizuje"; File = $drawingState; Edits = @(
        @{ Old = 'const float inv = 1.0f / std::sqrt(sx * sx + sy * sy + sz * sz);'
           New = 'const float inv = 1.0f;' }) },

    @{ Name = "svetlo: NaN projde do shaderu"; File = $drawingState; Edits = @(
        @{ Old = '            if (!(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z)))
            {
                return;
            }'
           New = '' }) },

    @{ Name = "svetlo: dlouhy vektor se pred kvadratem neskaluje"; File = $drawingState; Edits = @(
        @{ Old = 'const float sx = v.x / m, sy = v.y / m, sz = v.z / m;'
           New = 'const float sx = v.x, sy = v.y, sz = v.z;' }) },

    @{ Name = "svetlo: Lambert sviti dal od kamery"; File = $lambert; Edits = @(
        @{ Old = 'const LightColor I = lightOn(uni, tri.nx * uni.lightX + tri.ny * uni.lightY + tri.nz * uni.lightZ);'
           New = 'const LightColor I = lightOn(uni, tri.nz);' }) },

    @{ Name = "svetlo: TexturedLit sviti dal od kamery"; File = $texturedLit; Edits = @(
        @{ Old = 'float dotNL = tri.nx * uni.lightX'
           New = 'float dotNL = 0.0f * uni.lightX' }) },

    @{ Name = "svetlo: DIB svetlo do uniformu nepreda"; File = $geometryDib; Edits = @(
        @{ Old = 'drawingState.lightDirectionView(uniforms.lightX, uniforms.lightY, uniforms.lightZ);'
           New = '' }) },

    @{ Name = "svetlo: vychozi uniform nesviti od kamery"; File = $fragmentShader; Edits = @(
        @{ Old = 'float lightZ = 1.0f;'
           New = 'float lightZ = 0.0f;' }) },

    # streamovani textur (Streaming-12)
    @{ Name = "spsc: plna fronta se nepozna"; File = $spsc; Edits = @(
        @{ Old = '        if (full())
        {
            return false;
        }'
           New = '' }) },

    @{ Name = "spsc: vyber nezvetsi zacatek"; File = $spsc; Edits = @(
        @{ Old = 'head.store(next(begin), std::memory_order_release);'
           New = 'head.store(begin, std::memory_order_release);' }) },

    # Pozn.: prohozeni zapisu prvku a publikovani tail (chyba pametoveho
    # usporadani) tu mutaci neni - na x86 ji test dvou vlaken chyti jen
    # nahodou, takze by davala falesnou jistotu (revize Streaming-12).

    @{ Name = "mista: upload walk neprekoci streamovane misto"; File = $resourceManager; Edits = @(
        @{ Old = 'if (!textureIsStreamed(h))
                {
                    f(h, texture);
                }'
           New = 'f(h, texture);' }) },

    @{ Name = "mista: nahradni textura smi byt dynamicka"; File = $resourceManager; Edits = @(
        @{ Old = 'const bool fallbackOk = textures.isValid(fallback) && !textures.get(fallback).dynamic;'
           New = 'const bool fallbackOk = textures.isValid(fallback);' }) },

    @{ Name = "streaming siti: opakovany load jde do fronty znovu"; File = $meshStreaming; Edits = @(
        @{ Old = 'if (state.loaded)
            {
                return true;
            }
            if (state.retryIn'
           New = 'if (state.retryIn' }) },

    @{ Name = "streaming siti: po selhani bez odstupu"; File = $meshStreaming; Edits = @(
        @{ Old = 'if (state.retryIn > 0 || !send(state, true))'
           New = 'if (!send(state, true))' }) },

    @{ Name = "streaming siti: pustena sit zustane pripravena"; File = $meshStreaming; Edits = @(
        @{ Old = '            state.loaded = false;
            state.ready = false;'
           New = '            state.loaded = false;' }) },

    @{ Name = "streaming siti: zprava o starsim pozadavku plati"; File = $meshStreaming; Edits = @(
        @{ Old = 'if (!slot.loaded || slot.seq != outcome.seq)'
           New = 'if (!slot.loaded)' }) },

    @{ Name = "streaming siti: po vymene backendu zustane pripravena"; File = $meshStreaming; Edits = @(
        @{ Old = 'slot.ready = false;
                slot.retryIn = 0;'
           New = 'slot.retryIn = 0;' }) },

    @{ Name = "streaming siti: po vymene backendu se nevyzada znovu"; File = $meshStreaming; Edits = @(
        @{ Old = 'slot.repeat = slot.loaded;'
           New = 'slot.repeat = false;' }) },

    @{ Name = "streaming siti: rozpocet snimku se nehlida"; File = $meshStreaming; Edits = @(
        @{ Old = 'while (uploads < maxUploads && !streaming.outcomes.full() &&'
           New = 'while (!streaming.outcomes.full() &&' }) },

    @{ Name = "streaming siti: plna fronta zprav zpravu ztrati"; File = $meshStreaming; Edits = @(
        @{ Old = 'while (uploads < maxUploads && !streaming.outcomes.full() &&'
           New = 'while (uploads < maxUploads &&' }) },

    @{ Name = "streaming siti: selhani misto nevyprazdni"; File = $meshStreaming; Edits = @(
        @{ Old = 'if (!ready)
                    {'
           New = 'if (false)
                    {' }) },

    @{ Name = "streaming siti: neplatna data dojdou do backendu"; File = $meshStreaming; Edits = @(
        @{ Old = 'if (!mesh.isValid())'
           New = 'if (false)' }) },

    @{ Name = "streaming siti: obalka mista se zahodi"; File = $resources; Edits = @(
        @{ Old = '            meshBoundsByIndex[slot.index] = bounds;
            if (meshSources'
           New = '            if (meshSources' }) },

    @{ Name = "streaming siti: pripravenost textury bez ohledu na poradi"; File = $textureStreaming; Edits = @(
        @{ Old = 'w.ready = w.loaded && w.seq == done.seq;'
           New = 'w.ready = true;' }) },

    @{ Name = "streaming siti: sit uvolnena pod rukama karte"; File = $backendD3D12; Edits = @(
        @{ Old = '            commands.keep(std::move(*stored));
'
           New = '            stored->reset();
' }) },

    @{ Name = "streaming siti: krok neprevezme zpravy"; File = $logicPipeline; Edits = @(
        @{ Old = '            meshes.beginStep(dt);'
           New = '' }) },

    @{ Name = "streaming siti: render vlakno vysledky nezapoji"; File = $renderer; Edits = @(
        @{ Old = 'control.meshStreamer->applyResults(backend, kStreamedMeshesPerFrame);'
           New = '' }) },

    @{ Name = "streaming siti: odstup prezije vymenu backendu"; File = $meshStreaming; Edits = @(
        @{ Old = 'slot.retryIn = 0;   // selhani patrila predchozimu backendu'
           New = '' }) },

    @{ Name = "streaming siti: sit s vlastnimi hodnotami se zapoji"; File = $backendD3D12; Edits = @(
        @{ Old = 'if (staged->customCount != 0)'
           New = 'if (false)' }) },

    @{ Name = "d3d12 pamet karty: bez rezervy"; File = $apiD3D12; Edits = @(
        @{ Old = 'available - kSpare >= bytes'
           New = 'available >= bytes' }) },

    @{ Name = "d3d12 pamet karty: neznama pamet se bere jako plna"; File = $apiD3D12; Edits = @(
        @{ Old = 'available == UINT64_MAX || ('
           New = 'false || (UINT64_MAX != available && ' }) },

    @{ Name = "d3d12 pamet karty: zmensene urovne se nepocitaji"; File = $textureUploaderD3D12; Edits = @(
        @{ Old = 'pixels + pixels / 3'
           New = 'pixels' }) },

    @{ Name = "d3d12 pamet karty: sit se nehlida"; File = $meshUploaderD3D12; Edits = @(
        @{ Old = 'verifyVideoMemoryD3D12(connection->context, MeshD3D12::bytesOf(mesh), "streamovana sit");'
           New = '' }) },

    @{ Name = "streaming: retez nahradnich textur jen o jeden krok"; File = $submit; Edits = @(
        @{ Old = 'while (resources.textureIsStreamed(t) && !backend.textureResident(t)) [[unlikely]]'
           New = 'if (resources.textureIsStreamed(t) && !backend.textureResident(t)) [[unlikely]]' }) },

    @{ Name = "streaming: opakovany load jde do fronty znovu"; File = $textureStreaming; Edits = @(
        @{ Old = '            if (w.loaded && w.path == path)
            {
                return true;
            }'
           New = '' }) },

    @{ Name = "streaming: plna fronta presto zmeni stav mista"; File = $textureStreaming; Edits = @(
        @{ Old = 'return false;   // driv nez kopie cesty: hra to zkousi kazdy krok
            }'
           New = 'w.loaded = true;
                w.path = path;
                return false;
            }   // driv nez kopie cesty: hra to zkousi kazdy krok' }) },

    @{ Name = "streaming: odmitnuty load kopiruje cestu"; File = $textureStreaming; Edits = @(
        @{ Old = '}
            if (requests.full())'
           New = '}
            if (const std::string copy = path; requests.full())' }) },

    @{ Name = "streaming: release mista bez obsahu jde do fronty"; File = $textureStreaming; Edits = @(
        @{ Old = '            if (!w.loaded)
            {
                return true;
            }'
           New = '' }) },

    @{ Name = "streaming: rozpocet snimku se nehlida"; File = $textureStreaming; Edits = @(
        @{ Old = 'while (uploads < maxUploads && !streaming.attached.full())'
           New = 'while (!streaming.attached.full())' }) },

    @{ Name = "streaming: chyba nacteni dojde do backendu"; File = $textureStreaming; Edits = @(
        @{ Old = '{
                    r.kind = Result::Kind::Failed;
                    r.error = e.what();'
           New = '{
                    r.kind = Result::Kind::Loaded;
                    r.error = e.what();' }) },

    @{ Name = "streaming: selhani misto nevyprazdni"; File = $textureStreaming; Edits = @(
        @{ Old = 'backend.textureEvict(r.slot, &r.retiredContent);
            // plna fronta selhani'
           New = '// plna fronta selhani' }) },

    @{ Name = "streaming: selhani se logice neohlasi"; File = $textureStreaming; Edits = @(
        @{ Old = 'if (!streaming.failures.tryPush(TextureStreaming::Failure{ r.slot, r.seq }) && !failureDropReported)'
           New = 'if (false)' }) },

    @{ Name = "streaming: selhani starsiho pozadavku zrusi novejsi"; File = $textureStreaming; Edits = @(
        @{ Old = 'if (w.loaded && w.seq == f.seq)'
           New = 'if (w.loaded)' }) },

    @{ Name = "streaming: po selhani bez odstupu"; File = $textureStreaming; Edits = @(
        @{ Old = '            if (w.retryIn > 0)
            {
                return false;
            }'
           New = '' }) },

    @{ Name = "streaming: podrzeny vysledek se ztrati"; File = $textureStreaming; Edits = @(
        @{ Old = 'pending = std::move(r);
                pendingFull = true;'
           New = 'pending = std::move(r);' }) },

    @{ Name = "streaming: pusteni se pocita do rozpoctu"; File = $textureStreaming; Edits = @(
        @{ Old = 'Core::Log::debug("streaming textur: uvolneno misto %u za %.1f ms", unsigned(r.slot.index), ms);'
           New = '++uploads; Core::Log::debug("streaming textur: uvolneno misto %u za %.1f ms", unsigned(r.slot.index), ms);' }) },

    @{ Name = "telemetrie: usek se meri od zacatku snimku"; File = $telemetry; Edits = @(
        @{ Old = 'current.phaseMs[static_cast<size_t>(p)] += float((t - lastMark) * 1000.0);'
           New = 'current.phaseMs[static_cast<size_t>(p)] += float((t - frameStart) * 1000.0);' }) },

    @{ Name = "telemetrie: meznik useku se neposune"; File = $telemetry; Edits = @(
        @{ Old = 'current.phaseMs[static_cast<size_t>(p)] += float((t - lastMark) * 1000.0);
            lastMark = t;'
           New = 'current.phaseMs[static_cast<size_t>(p)] += float((t - lastMark) * 1000.0);' }) },

    @{ Name = "telemetrie: strop hlaseni zaseku se ignoruje"; File = $telemetry; Edits = @(
        @{ Old = 'if (spikeCount < config.maxSpikesPerWindow && spikeCount < spikeQueue.size())'
           New = 'if (spikeCount < spikeQueue.size())' }) },

    @{ Name = "telemetrie: okno se po souhrnu nevynuluje"; File = $telemetry; Edits = @(
        @{ Old = '                window = Summary{};'
           New = '' }) },

    @{ Name = "telemetrie: prumer deli spatnym poctem"; File = $telemetry; Edits = @(
        @{ Old = 'readySummary.avgTotalMs = float(sumTotal / window.frames);'
           New = 'readySummary.avgTotalMs = float(sumTotal / (window.frames + 1));' }) },

    @{ Name = "telemetrie: historie roste pres kapacitu"; File = $telemetry; Edits = @(
        @{ Old = 'if (history.size() < config.historyFrames)'
           New = 'if (config.historyFrames > 0)' }) },

    @{ Name = "telemetrie: plna historie drzi prvni snimky"; File = $telemetry; Edits = @(
        @{ Old = 'history[historyOldest] = current;'
           New = '' }) },

    @{ Name = "telemetrie: historie neni od nejstarsiho"; File = $telemetry; Edits = @(
        @{ Old = 'history.begin(), history.begin() + historyOldest, history.end(), ordered.begin()'
           New = 'history.begin(), history.begin(), history.end(), ordered.begin()' }) },

    @{ Name = "telemetrie: prepis historie se nevrati na zacatek"; File = $telemetry; Edits = @(
        @{ Old = '(historyOldest + 1 == history.size()) ? 0 : historyOldest + 1;'
           New = '(historyOldest + 1 == history.size()) ? historyOldest : historyOldest + 1;' }) },

    @{ Name = "telemetrie: zasek uz pod prahem"; File = $telemetry; Edits = @(
        @{ Old = 'if (current.totalMs > config.spikeMs || late)'
           New = 'if (current.totalMs > config.spikeMs * 0.1 || late)' }) },

    @{ Name = "telemetrie: souhrn neuvolni frontu zaseku"; File = $telemetry; Edits = @(
        @{ Old = '            summaryReady = false;
            spikeCount = 0;'
           New = '            summaryReady = false;' }) },

    @{ Name = "telemetrie: zahozena historie se nepocita"; File = $telemetry; Edits = @(
        @{ Old = 'droppedHistory += 1;'
           New = '' }) },

    @{ Name = "telemetrie: okno se neposune"; File = $telemetry; Edits = @(
        @{ Old = '                sumLate = 0.0;
                windowStart = t;'
           New = '                sumLate = 0.0;' }) },

    @{ Name = "telemetrie: jinde je vzdy nula"; File = $telemetry; Edits = @(
        @{ Old = 'return rest > 0.0f ? rest : 0.0f;'
           New = 'return 0.0f;' }) },

    @{ Name = "telemetrie: zpozdeni se nesoudi"; File = $telemetry; Edits = @(
        @{ Old = 'if (current.totalMs > config.spikeMs || late)'
           New = 'if (current.totalMs > config.spikeMs)' }) },

    @{ Name = "telemetrie: zpozdeni se nezaznamena"; File = $telemetry; Edits = @(
        @{ Old = '            current.lateMs = lateMs;'
           New = '' }) },

    @{ Name = "telemetrie: maximum zpozdeni se nesleduje"; File = $telemetry; Edits = @(
        @{ Old = '            if (current.lateMs > window.maxLateMs)
            {
                window.maxLateMs = current.lateMs;
            }'
           New = '' }) },

    @{ Name = "telemetrie: prumer zpozdeni se nescita"; File = $telemetry; Edits = @(
        @{ Old = 'sumLate += current.lateMs;'
           New = '' }) },

    @{ Name = "telemetrie: zpozdeni s prohozenym znamenkem"; File = $telemetry; Edits = @(
        @{ Old = 'const double late = (startedAt - scheduledAt) * 1000.0;'
           New = 'const double late = (scheduledAt - startedAt) * 1000.0;' }) },

    @{ Name = "telemetrie: hlaseni uvadi zpozdeni vzdy"; File = $telemetry; Edits = @(
        @{ Old = 'if (record.lateMs > 0.0f)
        {
            line.add(" | zpozdeni %.1f", double(record.lateMs));
        }'
           New = 'line.add(" | zpozdeni %.1f", double(record.lateMs));' }) },

    @{ Name = "telemetrie: CSV bez zpozdeni"; File = $telemetry; Edits = @(
        @{ Old = 'std::snprintf(buf, sizeof(buf), ";%.3f;%.3f", record.totalMs, record.lateMs);'
           New = 'std::snprintf(buf, sizeof(buf), ";%.3f", record.totalMs);' }) },

    @{ Name = "telemetrie: tecka ve slozce je koncovka"; File = $telemetry; Edits = @(
        @{ Old = 'const bool hasExt = dot != std::string::npos && dot > nameStart;'
           New = 'const bool hasExt = dot != std::string::npos && dot > 0;' }) },

    @{ Name = "logika: znacka update pred update hry"; File = $logicPipeline; Edits = @(
        @{ Old = '            LogicStep logicStep(static_cast<float>(dt), input, textures, meshes, rendering);'
           New = '            markPhase(Core::LogicPhase::Update);
            LogicStep logicStep(static_cast<float>(dt), input, textures, meshes, rendering);' }) },

    @{ Name = "logika: znacka publikace chybi"; File = $logicPipeline; Edits = @(
        @{ Old = '            markPhase(Core::LogicPhase::Publish);'
           New = '' }) },

    @{ Name = "cas: logicky cas kroku neroste"; File = $timeManager; Edits = @(
        @{ Old = '            m_logicalTime += m_fixedDelta;
            if constexpr'
           New = '            if constexpr' }) },

    @{ Name = "cas: pred krokem se nenecha rezerva"; File = $timeManager; Edits = @(
        @{ Old = 'sleeper.sleep(timeToWait - slack);'
           New = 'sleeper.sleep(timeToWait);' }) },

    @{ Name = "cas: zbytek do kroku se nedotoci"; File = $timeManager; Edits = @(
        @{ Old = 'while (m_accumulator < m_fixedDelta)'
           New = 'while (false)' }) },

    @{ Name = "cas: spi se i uvnitr rezervy"; File = $timeManager; Edits = @(
        @{ Old = 'if (timeToWait > slack)'
           New = 'if (true)' }) },

    @{ Name = "uspani: casovac ma spatne jednotky"; File = $sleeperWin32; Edits = @(
        @{ Old = 'seconds * 1.0e7'
           New = 'seconds * 1.0e6' }) },

    @{ Name = "odrezani: davka neodrezava"; File = $submit; Edits = @(
        @{ Old = '                    if (culling.outside(draw.model, bounds))
                    {
                        continue;   // mimo pohled
                    }'
           New = '                       // mimo pohled' }) },

    @{ Name = "odrezani: samostatny draw neodrezava"; File = $submit; Edits = @(
        @{ Old = '                    if (!culling.outside(head.model, bounds))   // jinak mimo pohled
                    {
                        backend.drawMesh(drawingState, head.mesh, head.model, head.color, material.wireframe);
                    }'
           New = '                       // jinak mimo pohled
                        backend.drawMesh(drawingState, head.mesh, head.model, head.color, material.wireframe);' }) },

    @{ Name = "odrezani: odrezana instance davku ukonci"; File = $submit; Edits = @(
        @{ Old = 'continue;   // mimo pohled'
           New = 'break;   // mimo pohled' }) },

    @{ Name = "odrezani: porovnava po deleni w (NDC)"; File = $bounds; Edits = @(
        @{ Old = 'if (point.x < -point.w)'
           New = 'if (point.w != 0.0f && point.x / point.w < -1.0f)' },
        @{ Old = 'if (point.x > point.w)'
           New = 'if (point.w != 0.0f && point.x / point.w > 1.0f)' },
        @{ Old = 'if (point.y < -point.w)'
           New = 'if (point.w != 0.0f && point.y / point.w < -1.0f)' },
        @{ Old = 'if (point.y > point.w)'
           New = 'if (point.w != 0.0f && point.y / point.w > 1.0f)' },
        @{ Old = 'if (point.z < -point.w)'
           New = 'if (point.w != 0.0f && point.z / point.w < -1.0f)' },
        @{ Old = 'if (point.z > point.w)'
           New = 'if (point.w != 0.0f && point.z / point.w > 1.0f)' }) },

    @{ Name = "odrezani: pohled se bere jednou pro cely seznam"; File = $submit; Edits = @(
        @{ Old = "const Culling culling(drawingState, *material.vertexShader);`n`n"
           New = "static const Culling culling(drawingState, *material.vertexShader);`n`n" }) },

    @{ Name = "odrezani: staci jeden roh mimo"; File = $bounds; Edits = @(
        @{ Old = 'if (behind == pointCount)'
           New = 'if (behind >= 1)' }) },

    @{ Name = "odrezani: chybi vzdalena rovina"; File = $bounds; Edits = @(
        @{ Old = '        if (point.z > point.w)
        {
            ++planes[5];
        }'
           New = '' }) },

    @{ Name = "odrezani: obalka vynecha posledni vrchol"; File = $bounds; Edits = @(
        @{ Old = 'for (const Vec4& v : vertices)
    {'
           New = 'for (size_t k = 0; k + 1 < vertices.size(); ++k)
    {
        const Vec4& v = vertices[k];' }) },

    @{ Name = "odrezani: dynamicky mesh si obalku necha"; File = $resources; Edits = @(
        @{ Old = '            if (h.index < meshBoundsByIndex.size())
            {
                meshBoundsByIndex[h.index].bounded = false;
            }'
           New = '' }) },

    @{ Name = "titulek: jmeno aplikace chybi"; File = $renderer; Edits = @(
        @{ Old = 'static_cast<int>(in.appName.size()), in.appName.data(), in.appName.empty() ? "" : " \u00b7 ",'
           New = '0, "", "",' }) },

    @{ Name = "ambient: SetLight ho do stavu kresleni neprenese"; File = $submit; Edits = @(
        @{ Old = 'r.drawingState.lightAmbient = clampedLight(c.light.ambient);'
           New = '' }) },

    @{ Name = "ambient: neoreze se"; File = $submit; Edits = @(
        @{ Old = 'r.drawingState.lightAmbient = clampedLight(c.light.ambient);'
           New = 'r.drawingState.lightAmbient = c.light.ambient;' }) },

    @{ Name = "ambient: DIB ho do uniformu nepreda"; File = $geometryDib; Edits = @(
        @{ Old = 'uniforms.ambient = drawingState.lightAmbient;'
           New = '' }) },

    @{ Name = "ambient: TexturedLit bere pevnou konstantu"; File = $shaderTexturedLit; Edits = @(
        @{ Old = 'const LightColor I = lightOn(uni, dotNL);'
           New = 'const LightColor I = lightOn(ShaderUniforms{ .lightX = 0.0f }, dotNL);' }) },

    @{ Name = "ambient: Lambert bere pevnou konstantu"; File = $lambert; Edits = @(
        @{ Old = 'lightOn(uni, tri.nx'
           New = 'lightOn(ShaderUniforms{ .lightX = 0.0f }, tri.nx' }) },

    @{ Name = "barevne svetlo: TexturedLit ma modrou podle cervene"; File = $shaderTexturedLit; Edits = @(
        @{ Old = 'uint32_t(I.b * 256.0f)'
           New = 'uint32_t(I.r * 256.0f)' }) },

    @{ Name = "barevne svetlo: soucet se neorizne"; File = $fragmentShader; Edits = @(
        @{ Old = '        if (c.g > 1.0f)
        {
            c.g = 1.0f;
        }'
           New = '' }) },

    @{ Name = "barevne svetlo: karta dostane jen bile"; File = $drawConstants; Edits = @(
        @{ Old = 'set(u[9], diffuse.r, diffuse.g, diffuse.b, float(samples));'
           New = 'set(u[9], diffuse.r, diffuse.r, diffuse.r, float(samples));' }) },

    @{ Name = "odstin: podle zadane textury, ne te, ktera se kresli"; File = $submit; Edits = @(
        @{ Old = 'resources.textureDebugTint(t)'
           New = 'resources.textureDebugTint(material.texture)' }) },

    @{ Name = "odstin: i bez priznaku"; File = $submit; Edits = @(
        @{ Old = 'debugTint ? resources.textureDebugTint(t) : 0xFFFFFFFFu'
           New = 'resources.textureDebugTint(t)' }) },

    @{ Name = "odstin: kanal se nenasobi odstinem"; File = $shaderTexturedLit; Edits = @(
        @{ Old = 'const uint32_t g = (((c >> 8) & 0xFFu) * (((tint >> 8) & 0xFFu) + 1u)) >> 8;'
           New = 'const uint32_t g = (c >> 8) & 0xFFu;' }) },

    @{ Name = "streaming: po opakovanem selhani odstup neroste"; File = $textureStreaming; Edits = @(
        @{ Old = '++w.failStreak;'
           New = '' }) },

    @{ Name = "nahravani: nedokoncene nahrani se zapoji"; File = $textureStreaming; Edits = @(
        @{ Old = '                    if (status == StagedStatus::Pending)
                    {
                        break;   // nahrava se, pristi snimek
                    }'
           New = '                       // nahrava se, pristi snimek' }) },

    @{ Name = "nahravani: nedokoncene nahrani se preskoci (predbehne poradi)"; File = $textureStreaming; Edits = @(
        @{ Old = 'break;   // nahrava se, pristi snimek
                    }'
           New = 'heldValid = false;
                        held = Result{};
                        continue;
                    }   // nahrava se, pristi snimek' }) },

    @{ Name = "2D: obdelnik pokryje i pixel, jehoz stred v nem nelezi"; File = $overlayPixel; Edits = @(
        @{ Old = 'std::ceil(edge - 0.5f)'
           New = 'std::floor(edge)' }) },

    @{ Name = "2D: pruhledny texel prepise obraz"; File = $overlayPixel; Edits = @(
        @{ Old = 'overlayMultiplied(texel >> 24, color >> 24)'
           New = '(color >> 24)' },
        @{ Old = 'if (texel >> 24 == 0)'
           New = 'if (texel == 0)' }) },

    @{ Name = "2D: obrazek se do zaporu neopakuje"; File = $overlayPixel; Edits = @(
        @{ Old = 'inside += 1.0f;'
           New = 'inside = 0.0f;' }) },

    @{ Name = "2D po dlazdicich: chybi posledni sloupec dlazdic"; File = $overlayTiles; Edits = @(
        @{ Old = 'column <= range.lastColumn'
           New = 'column < range.lastColumn' }) },

    @{ Name = "2D po dlazdicich: obracene poradi"; File = $overlayTiles; Edits = @(
        @{ Old = 'refList[startList[tile]++] = i;'
           New = 'refList[startList[tile]++] = spanTotal - 1 - i;' }) },

    @{ Name = "2D po dlazdicich: co se neveslo, se ztrati"; File = $overlayTiles; Edits = @(
        @{ Old = 'processed = spanQuads[i];   // tento a dalsi az priste'
           New = '' }) },

    @{ Name = "konzole: mereni skonci po prvnim snimku"; File = $frameMeasurement; Edits = @(
        @{ Old = 'if (measured.seconds < wantedSeconds || measured.seconds <= 0.0)'
           New = 'if (measured.seconds <= 0.0)' }) },

    @{ Name = "konzole: nove mereni pocita i snimky stareho"; File = $frameMeasurement; Edits = @(
        @{ Old = 'std::fill(buckets.begin(), buckets.end(), 0u);'
           New = '' }) },

    @{ Name = "konzole: 1% Low z medianu"; File = $frameMeasurement; Edits = @(
        @{ Old = 'percentileFps(0.99)'
           New = 'percentileFps(0.5)' }) },

    @{ Name = "konzole: measure vezme cizi vysledek"; File = $gameConsole; Edits = @(
        @{ Old = 'if (result.id == job.measuring)'
           New = 'if (result.id != 0)' }) },

    @{ Name = "konzole: measure nepozdrzi dalsi prikazy"; File = $gameConsole; Edits = @(
        @{ Old = 'job.wait > 0.0f || job.measuring != 0;'
           New = 'job.wait > 0.0f;' }) },

    @{ Name = "konzole: show log bere i bezne zpravy"; File = $consoleLog; Edits = @(
        @{ Old = 'if (level != Core::LogLevel::Error && level != Core::LogLevel::Warning)'
           New = 'if (level == Core::LogLevel::Debug)' }) },

    @{ Name = "konzole: zahozene hlaseni se nepocita"; File = $consoleLog; Edits = @(
        @{ Old = 'missedLines.fetch_add(1, std::memory_order_relaxed);'
           New = '' }) },

    @{ Name = "fpscounter: dalsi snimek pridava k minulemu"; File = $fpsCounter; Edits = @(
        @{ Old = '            list.reset();
'
           New = '' }) },

    @{ Name = "smycka: zadost o mereni se nevybere"; File = $renderer; Edits = @(
        @{ Old = 'measurement.start(wanted.id, wanted.milliseconds / 1000.0, timer.sinceStart());'
           New = '' }) },

    @{ Name = "fpscounter: kresli se i pres otevrenou konzoli"; File = $framePipeline; Edits = @(
        @{ Old = 'shownFps > 0.0 && !consoleOpen'
           New = 'shownFps > 0.0' }) },

    @{ Name = "fpscounter: kresli se i vypnute"; File = $renderer; Edits = @(
        @{ Old = 'control.links.fpsCounter.load(std::memory_order_relaxed) ? lastFps : 0.0'
           New = 'lastFps' }) },

    @{ Name = "konzole: logika se meri i po konci useku"; File = $gameConsole; Edits = @(
        @{ Old = 'if (begin - measuringStart >= measuredSeconds)'
           New = 'if (measuredSeconds < 0.0)' }) },

    @{ Name = "konzole: zmena vykreslovani mereni neukonci"; File = $gameConsole; Edits = @(
        @{ Old = 'endMeasurement(job, "měření přerušila změna vykreslování\n", false);'
           New = '' }) },

    @{ Name = "import: nepovedene nacteni ukonci hru"; File = $hostRun; Edits = @(
        @{ Old = '                refuse(error);
                return;
            }
            if (!running.isRunning())'
           New = '                throw;
            }
            if (!running.isRunning())' }) },

    @{ Name = "import: po neuspechu se nekresli dosavadni scena"; File = $hostRun; Edits = @(
        @{ Old = 'restartRendering(rendering, backends, world->surroundings(platform, links, settings), world->logic, running);'
           New = 'restartRendering(rendering, backends, next->surroundings(platform, links, settings), next->logic, running);' }) },

    @{ Name = "import: ztrata karty behem nacitani se nepozna"; File = $hostRun; Edits = @(
        @{ Old = '            if (rendering->deviceLost())
            {
                // nejdriv'
           New = '            if (false)
            {
                // nejdriv' }) },

    @{ Name = "import: pohyb mysi z nacitani dostane nova hra"; File = $hostRun; Edits = @(
        @{ Old = '                            input.mouse.dropMotion();
'
           New = '' }) },

    @{ Name = "import: nova hra zanikne driv nez jeji vykreslovani"; File = $hostRun; Edits = @(
        @{ Old = '            std::swap(world, next);
            world->logic.takeConsole(next->logic);
'
           New = '            next->logic.takeConsole(world->logic);
            std::swap(world, next);
' }) },

    @{ Name = "import: nova hra nedostane konzoli"; File = $hostRun; Edits = @(
        @{ Old = '            world->logic.takeConsole(next->logic);
'
           New = '' }) },

    @{ Name = "import: vymena zustane u stare hry"; File = $hostRun; Edits = @(
        @{ Old = '            std::swap(world, next);
'
           New = '' }) },

    @{ Name = "import: krok logiky zustane podle prvni sceny"; File = $hostRun; Edits = @(
        @{ Old = '                                if (world->logicHz != hzBefore)'
           New = '                                if (world->logicHz < 0.0f)' }) },

    @{ Name = "import: nacteni zastavi vykreslovani predem"; File = $hostRun; Edits = @(
        @{ Old = '            std::unique_ptr<GameWorld<Game, OS>> next;
            try
            {'
           New = '            std::unique_ptr<GameWorld<Game, OS>> next;
            rendering->stopAndJoin();
            try
            {' }) },

    @{ Name = "import: dalsi prikaz na novou scenu neceka"; File = $gameConsole; Edits = @(
        @{ Old = '            links.changeScene(name);
            waitForRendering();'
           New = '            links.changeScene(name);' }) },

    @{ Name = "import: bez jmena se presto zada"; File = $gameConsole; Edits = @(
        @{ Old = '                out.fail("čekám: <scéna>, nabídka se ukáže při psaní");
                return;'
           New = '                out.fail("čekám: <scéna>, nabídka se ukáže při psaní");' }) },

    @{ Name = "import: prikazy stare hry zustanou"; File = $gameConsole; Edits = @(
        @{ Old = '            table = {};
            startValues.clear();
            addOwnCommands();
'
           New = '            startValues.clear();
' }) },

    @{ Name = "import: reset vraci hodnoty stare hry"; File = $gameConsole; Edits = @(
        @{ Old = '            table = {};
            startValues.clear();'
           New = '            table = {};' }) },

    @{ Name = "import: aliasy se ztrati"; File = $gameConsole; Edits = @(
        @{ Old = '            for (const Shortcut& alias : std::exchange(aliases, {}))'
           New = '            for (const Shortcut& alias : std::vector<Shortcut>{})' }) },

    @{ Name = "konzole: measure ceka na vysledek navzdy"; File = $gameConsole; Edits = @(
        @{ Old = 'else if (job.measureLeft < 0.0f)'
           New = 'else if (job.measureLeft < -1000.0f)' }) },

    @{ Name = "nahravani: nahravac zanikne driv nez nahrane textury"; File = $textureStreaming; Edits = @(
        @{ Old = '        std::optional<Uploader> uploader;
'
           New = '' },
        @{ Old = '        bool pendingFull = false;
'
           New = '        bool pendingFull = false;
        std::optional<Uploader> uploader;
' }) },

    @{ Name = "nahravani: nepovedene nahrani se zapoji"; File = $textureStreaming; Edits = @(
        @{ Old = 'if (status == StagedStatus::Failed)'
           New = 'if (false)' }) },

    @{ Name = "streaming: DIB vymena obsahu stary obsah volajicimu neda"; File = $residencyDib; Edits = @(
        @{ Old = 'textureEvict(h, retired);   // stary obsah do retired (nebo se uvolni)'
           New = '' }) },

    @{ Name = "streaming: misto bez obsahu nekresli nahradni texturu"; File = $submit; Edits = @(
        @{ Old = 'while (resources.textureIsStreamed(t) && !backend.textureResident(t)) [[unlikely]]'
           New = 'while (false)' }) },

    @{ Name = "streaming: DIB evict obsah volajicimu neda"; File = $residencyDib; Edits = @(
        @{ Old = 'if (retired)
                {
                    retired->levels = std::move(entry.rip);   // uvolni volajici jinde
                }'
           New = 'if (retired) {}' }) },

    # render strana streamovani bez operaci haldy (Chyba-23)
    @{ Name = "bez haldy: render strana uvolni vysledek sama"; File = $textureStreaming; Edits = @(
        @{ Old = 'if (retired.tryPush(r))'
           New = 'if (false)' }) },

    @{ Name = "bez haldy: vyber z fronty vytvori docasny prvek"; File = $spsc; Edits = @(
        @{ Old = 'out = std::move(slots[begin]);   // misto zustane vyprazdnene presunem'
           New = 'out = std::move(slots[begin]); slots[begin] = T{};' }) },

    @{ Name = "bez haldy: DIB evict docasnym TextureRef"; File = $residencyDib; Edits = @(
        @{ Old = '// alokovala pomocne objekty svych vektoru (Chyba-23)'
           New = '// alokovala pomocne objekty svych vektoru (Chyba-23)
            entry = {};' }) },

    @{ Name = "bez haldy: pracovni vlakno vracene vysledky neuvolni"; File = $textureStreaming; Edits = @(
        @{ Old = '                while (retired.tryPop(done))
                {
                    done = Result{};
                }'
           New = '' }) },

    @{ Name = "streaming: DIB misto vzorkuje s prohozenym rozmerem"; File = $residencyDib; Edits = @(
        @{ Old = 'view.width = entry->width;
                view.height = entry->height;'
           New = 'view.width = entry->height;
                view.height = entry->width;' }) },

    @{ Name = "bez haldy: DIB nahrani meshe nepripravi pracovni pole"; File = $backendDib; Edits = @(
        @{ Old = 'geometry.reserveVertices(mesh.positions.size());'
           New = '' }) },

    @{ Name = "bez haldy: DIB textureReserve misto nepripravi"; File = $residencyDib; Edits = @(
        @{ Old = 'void textureReserve(Assets::TextureHandle h)
        {
            textures.reserve(h);
        }'
           New = 'void textureReserve(Assets::TextureHandle) {}' }) },

    @{ Name = "streaming: DIB stream nevymeni stary obsah"; File = $residencyDib; Edits = @(
        @{ Old = 'textureEvict(h, retired);   // stary obsah do retired (nebo se uvolni)'
           New = 'if (textureResident(h)) return true;' }) },

    # binarni format siti .glmesh (Streaming-6)
    @{ Name = "glmesh: delsi soubor projde"; File = $glmesh; Edits = @(
        @{ Old = 'if (uint64_t(size) != header.totalSize)'
           New = 'if (uint64_t(size) < header.totalSize)' }) },

    @{ Name = "glmesh: index mimo vrcholy projde"; File = $glmesh; Edits = @(
        @{ Old = 'if (indices[i] >= vertexCount)'
           New = 'if (indices[i] > vertexCount)' }) },

    @{ Name = "glmesh: UV se ignoruji"; File = $glmesh; Edits = @(
        @{ Old = 'Geometry::MeshData mesh{ std::move(positions), std::move(indices), std::move(uvs) };'
           New = 'Geometry::MeshData mesh{ std::move(positions), std::move(indices) };' }) },

    @{ Name = "glmesh: verze se nekontroluje"; File = $glmesh; Edits = @(
        @{ Old = 'if (version != GlmeshLoader::kVersion)'
           New = 'if (false)' }) },

    @{ Name = "glmesh: NaN v pozici projde"; File = $glmesh; Edits = @(
        @{ Old = 'if (!std::isfinite(xyz[0]) || !std::isfinite(xyz[1]) || !std::isfinite(xyz[2]))'
           New = 'if (false)' }) },

    @{ Name = "glmesh: velikost se pocita v 32 bitech"; File = $glmesh; Edits = @(
        @{ Old = 'header.positionBytes = uint64_t(header.vertexCount) * 12u;'
           New = 'header.positionBytes = uint32_t(header.vertexCount * 12u);' }) },

    @{ Name = "glmesh: nulovy pocet indexu projde"; File = $glmesh; Edits = @(
        @{ Old = 'if (header.indexCount == 0 || header.indexCount % 3 != 0)'
           New = 'if (header.indexCount % 3 != 0)' }) },

    @{ Name = "glmesh: nekonecno v pozici projde"; File = $glmesh; Edits = @(
        @{ Old = 'if (!std::isfinite(xyz[0]) || !std::isfinite(xyz[1]) || !std::isfinite(xyz[2]))'
           New = 'if (std::isnan(xyz[0]) || std::isnan(xyz[1]) || std::isnan(xyz[2]))' }) },

    @{ Name = "glmesh: load ztrati cestu v hlasce"; File = $glmesh; Edits = @(
        @{ Old = 'throw std::runtime_error(std::string(e.what()) + " [" + path + "]");'
           New = 'throw std::runtime_error(std::string(e.what()));' }) },

    # OBJ s texturovacimi souradnicemi (Funkce-13)
    @{ Name = "obj: v z vt se neotoci"; File = $objLoader; Edits = @(
        @{ Old = 'uvs.push_back(1.0f - v);'
           New = 'uvs.push_back(v);' }) },

    @{ Name = "obj: obecna cesta bere vt podle indexu pozice"; File = $objLoader; Edits = @(
        @{ Old = 'outUvs.push_back(uvs[2 * size_t(corner.uv)]);'
           New = 'outUvs.push_back(uvs[2 * size_t(corner.position)]);' }) },

    @{ Name = "obj: dvojice (v, vt) se nerozlisuji podle vt"; File = $objLoader; Edits = @(
        @{ Old = 'const uint64_t key = (static_cast<uint64_t>(corner.position) << 32) | corner.uv;'
           New = 'const uint64_t key = static_cast<uint64_t>(corner.position);' }) },

    @{ Name = "obj: rychla cesta bez kontroly shody indexu"; File = $objLoader; Edits = @(
        @{ Old = 'if (corner.position != corner.uv)'
           New = 'if (false)' }) },

    @{ Name = "obj: smichane facy s vt a bez nej projdou"; File = $objLoader; Edits = @(
        @{ Old = '            {
                fail("facy s vt a bez vt nejdou smichat", lineNo);
            }'
           New = '                ;' }) },

    @{ Name = "obj: vt bez v se odmitne"; File = $objLoader; Edits = @(
        @{ Old = 'float v = vToken.empty() ? 0.0f : parseFloat(vToken, lineNo);'
           New = 'float v = parseFloat(vToken, lineNo);' }) },

    @{ Name = "obj: fac s vt jen u nekterych rohu projde"; File = $objLoader; Edits = @(
        @{ Old = '            if (withUv != 0 && withUv != face.size())
            {
                fail("fac ma vt jen u nekterych rohu", lineNo);
            }'
           New = '' }) },

    @{ Name = "obj: BOM na zacatku souboru se neodstrani (Chyba-11)"; File = $objLoader; Edits = @(
        @{ Old = '        if (rest.substr(0, 3) == "\xEF\xBB\xBF")
        {
            rest.remove_prefix(3);
        }'
           New = '' }) },

    @{ Name = "obj: zbytek tokenu za cislem projde (Chyba-11)"; File = $objLoader; Edits = @(
        @{ Old = 'if (ec != std::errc() || ptr != token.data() + token.size() || !std::isfinite(value))'
           New = 'if (ec != std::errc() || !std::isfinite(value))' }) },

    @{ Name = "obj: nan a inf v souradnici projdou"; File = $objLoader; Edits = @(
        @{ Old = 'if (ec != std::errc() || ptr != token.data() + token.size() || !std::isfinite(value))'
           New = 'if (ec != std::errc() || ptr != token.data() + token.size())' }) },

    @{ Name = "obj: cesta se otevre v ANSI kodove strance (Chyba-11)"; File = $objLoader; Edits = @(
        @{ Old = 'std::ifstream file(Core::pathFromUtf8(path), std::ios::binary);'
           New = 'std::ifstream file(path, std::ios::binary);' }) },

    @{ Name = "glmesh: cesta se otevre v ANSI kodove strance (Chyba-11)"; File = $glmesh; Edits = @(
        @{ Old = 'std::ifstream file(Core::pathFromUtf8(path), std::ios::binary | std::ios::ate);'
           New = 'std::ifstream file(path, std::ios::binary | std::ios::ate);' }) },

    @{ Name = "utf8: zbytecne dlouhy zapis projde (Chyba-11)"; File = $utf8; Edits = @(
        @{ Old = 'truncated || code < minimum || code'
           New = 'truncated || code' }) },

    @{ Name = "utf8: nahradni polovina zapsana v UTF-8 projde"; File = $utf8; Edits = @(
        @{ Old = 'code > 0x10FFFF || surrogate)'
           New = 'code > 0x10FFFF)' }) },

    @{ Name = "utf8: znak mimo BMP bez dvojice nahradnich polovin"; File = $utf8Path; Edits = @(
        @{ Old = 'wide.push_back(static_cast<wchar_t>(0xDC00 + (code & 0x3FF)));'
           New = '' }) },

    @{ Name = "utf8: useknuta sekvence pohlti nasledujici znak"; File = $utf8; Edits = @(
        @{ Old = 'position += bytesRead;'
           New = 'position += length;' }) },

    @{ Name = "utf8: pathToUtf8 nespoji dvojici nahradnich polovin"; File = $utf8Path; Edits = @(
        @{ Old = 'code = 0x10000 + ((code - 0xD800) << 10) + (static_cast<char32_t>(wide[i + 1]) - 0xDC00);
                ++i;'
           New = 'code = 0xFFFD;' }) },

    @{ Name = "utf8: pathToUtf8 zapise osamelou polovinu bez nahrady"; File = $utf8Path; Edits = @(
        @{ Old = '            else if (code >= 0xD800 && code <= 0xDFFF)
            {
                code = 0xFFFD;
            }'
           New = '' }) },

    @{ Name = "text chyby: UTF-8 se cte jako ANSI"; File = $fatalError; Edits = @(
        @{ Old = 'std::wstring text = widen(CP_UTF8, MB_ERR_INVALID_CHARS);'
           New = 'std::wstring text = widen(CP_ACP, 0);' }) },

    @{ Name = "text chyby: text mimo UTF-8 zmizi"; File = $fatalError; Edits = @(
        @{ Old = '        if (text.empty())
        {
            text = widen(CP_ACP, 0);
        }'
           New = '' }) },

    @{ Name = "text chyby: neplatne UTF-8 se nahradi misto prevodu z ANSI"; File = $fatalError; Edits = @(
        @{ Old = 'std::wstring text = widen(CP_UTF8, MB_ERR_INVALID_CHARS);'
           New = 'std::wstring text = widen(CP_UTF8, 0);' }) },

    @{ Name = "text chyby: koncova nula zustane v textu"; File = $fatalError; Edits = @(
        @{ Old = 'wide.resize(std::wcslen(wide.c_str()));   // bez koncove nuly'
           New = '' }) },

    @{ Name = "prikazova radka: argumenty v ANSI misto UTF-8"; File = $commandLine; Edits = @(
        @{ Old = 'WideCharToMultiByte(CP_UTF8, 0, arg, -1, nullptr, 0, nullptr, nullptr);'
           New = 'WideCharToMultiByte(CP_ACP, 0, arg, -1, nullptr, 0, nullptr, nullptr);' },
        @{ Old = 'WideCharToMultiByte(CP_UTF8, 0, arg, -1, utf8.data(), length, nullptr, nullptr);'
           New = 'WideCharToMultiByte(CP_ACP, 0, arg, -1, utf8.data(), length, nullptr, nullptr);' }) },

    @{ Name = "prikazova radka: prazdna radka vrati cestu k programu"; File = $commandLine; Edits = @(
        @{ Old = 'if (commandLine == nullptr || commandLine[0] == L''\0'')'
           New = 'if (commandLine == nullptr)' }) },

    @{ Name = "prikazova radka: koncova nula zustane v argumentu"; File = $commandLine; Edits = @(
        @{ Old = 'utf8.resize(static_cast<size_t>(length) - 1); // bez koncove nuly'
           New = '' }) },

    @{ Name = "telemetrie: CSV se otevre v ANSI kodove strance (Chyba-11)"; File = $telemetry; Edits = @(
        @{ Old = 'std::ofstream out(pathFromUtf8(path), std::ios::binary);'
           New = 'std::ofstream out(path, std::ios::binary);' }) },

    @{ Name = "obj: dve znamenka (+-1) projdou"; File = $objLoader; Edits = @(
        @{ Old = 'if (!token.empty() && (token.front() == ''-'' || token.front() == ''+''))'
           New = 'if (false)' }) },

    @{ Name = "jizda: natoceni praveho kola pocitane pro leve (Chyba-24)"; File = $bicycle; Edits = @(
        @{ Old = 'return atan(params.wheelBase / (getIcr() + params.wheelTrack * 0.5f));'
           New = 'return atan(params.wheelBase / (getIcr() - params.wheelTrack * 0.5f));' }) },

    @{ Name = "jizda: vzdalenost zadniho praveho kola od ICR jako u leveho (Chyba-24)"; File = $bicycle; Edits = @(
        @{ Old = 'return fabs(getIcr() + params.wheelTrack * 0.5f);'
           New = 'return fabs(getIcr() - params.wheelTrack * 0.5f);' }) },

    @{ Name = "config: save nezapise radek volantu (Test-9)"; File = $appConfig; Edits = @(
        @{ Old = '<< "log = " << boolText(wheelLog) << "\n";'
           New = '<< "\n";' }) },

    @{ Name = "config: loadOrCreate chybejici soubor nevytvori (Test-9)"; File = $appConfig; Edits = @(
        @{ Old = 'if (cfg.save(fileName))'
           New = 'if (false)' }) },

    @{ Name = "rasterizace: hranicni pixel patri obema trojuhelnikum"; File = $rasterizer; Edits = @(
        @{ Old = 'const bool topLeft = (dy < 0) || (dy == 0 && dx > 0);'
           New = 'const bool topLeft = true;' }) },

    @{ Name = "rasterizace: hranicni pixel nepatri nikomu"; File = $rasterizer; Edits = @(
        @{ Old = 'const bool topLeft = (dy < 0) || (dy == 0 && dx > 0);'
           New = 'const bool topLeft = false;' }) },

    @{ Name = "rasterizace: pravidlo dolni a prave hrany"; File = $rasterizer; Edits = @(
        @{ Old = 'const bool topLeft = (dy < 0) || (dy == 0 && dx > 0);'
           New = 'const bool topLeft = (dy > 0) || (dy == 0 && dx < 0);' }) },

    @{ Name = "rasterizace: mrizka 1/16 px misto 1/256"; File = $rasterizer; Edits = @(
        @{ Old = 'static constexpr int kSubBits = 8;'
           New = 'static constexpr int kSubBits = 4;' }) },

    @{ Name = "rasterizace: pokryti podle rohu pixelu misto stredu"; File = $rasterizer; Edits = @(
        @{ Old = 'const int64_t originX = int64_t(bxMin) * kSubScale + kSubScale / 2;'
           New = 'const int64_t originX = int64_t(bxMin) * kSubScale;' }) },

    @{ Name = "rasterizace: obracene vinuti neprohodi hloubku"; File = $rasterizer; Edits = @(
        @{ Old = 'std::swap(vz[1], vz[2]);'
           New = '' }) },

    @{ Name = "rasterizace: obracene vinuti se nekresli"; File = $rasterizer; Edits = @(
        @{ Old = 'if (area2 == 0)'
           New = 'if (area2 <= 0)' }) },

    @{ Name = "rasterizace: stejna hloubka prekresli"; File = $rasterizer; Edits = @(
        @{ Old = 'else if (z < depthRow[x])'
           New = 'else if (z <= depthRow[x])' }) },

    @{ Name = "rasterizace: hloubka se nezapise"; File = $rasterizer; Edits = @(
        @{ Old = 'depthRow[x] = z;'
           New = '' }) },

    @{ Name = "rasterizace: hloubka z rohu pixelu misto ze stredu"; File = $rasterizer; Edits = @(
        @{ Old = 'const float startDX = (float(bxMin) + 0.5f) - px[0];'
           New = 'const float startDX = float(bxMin) - px[0];' }) },

    @{ Name = "rasterizace: obalka o sloupec za pravy okraj"; File = $rasterizer; Edits = @(
        @{ Old = 'std::min(static_cast<int>(target.descriptor.width) - 1,'
           New = 'std::min(static_cast<int>(target.descriptor.width),' }) },

    @{ Name = "rasterizace: drateny trojuhelnik bez treti hrany"; File = $rasterizer; Edits = @(
        @{ Old = 'drawLine(target, lx2, ly2, lx0, ly0, color);'
           New = '' }) },

    @{ Name = "orezavani: prusecik bez kanonickeho poradi vrcholu"; File = $clip; Edits = @(
        @{ Old = 'const bool swapped = b.key < a.key;'
           New = 'const bool swapped = false;' }) },

    @{ Name = "orezavani: NaN vyjde jako uvnitr"; File = $clip; Edits = @(
        @{ Old = 'if (!(x >= -w))'
           New = 'if (x < -w)' }) },

    @{ Name = "orezavani: NaN a nekonecno projdou do clipperu"; File = $clip; Edits = @(
        @{ Old = '        if (!clipUsable(in[0]) || !clipUsable(in[1]) || !clipUsable(in[2]))
        {
            return 0;
        }'
           New = '' }) },

    @{ Name = "orezavani: nekonecne w projde rychlou cestou"; File = $clip; Edits = @(
        @{ Old = 'if (!(w > kClipMinW && w <= kClipMaxCoord))'
           New = 'if (!(w > kClipMinW))' }) },

    @{ Name = "orezavani: mez souradnice je na konci rozsahu floatu"; File = $clip; Edits = @(
        @{ Old = 'inline constexpr float kClipMaxCoord = 1e30f;'
           New = 'inline constexpr float kClipMaxCoord = 3.4e38f;' }) },

    @{ Name = "orezavani: pouzitelnost se overi jen u prvniho vrcholu"; File = $clip; Edits = @(
        @{ Old = 'if (!clipUsable(in[0]) || !clipUsable(in[1]) || !clipUsable(in[2]))'
           New = 'if (!clipUsable(in[0]))' }) },

    @{ Name = "orezavani: prohozene bity Bottom a Top"; File = $clip; Edits = @(
        @{ Old = 'oc |= kClipOutBottom;'
           New = 'oc |= kClipOutTop;' }) },

    @{ Name = "orezavani: ochranna rovina vpravo s opacnym znamenkem"; File = $clip; Edits = @(
        @{ Old = 'case kClipPlaneRight:  return kClipGuard * p.w - p.x;'
           New = 'case kClipPlaneRight:  return kClipGuard * p.w + p.x;' }) },

    @{ Name = "orezavani: rovina minimalniho w pousti nulu"; File = $clip; Edits = @(
        @{ Old = 'case kClipPlaneMinW:   return p.w - kClipMinW;'
           New = 'case kClipPlaneMinW:   return p.w;' }) },

    @{ Name = "orezavani: UV noveho vrcholu se neinterpoluje"; File = $clip; Edits = @(
        @{ Old = 'r.u = a.u + (b.u - a.u) * t;'
           New = 'r.u = a.u;' }) },

    @{ Name = "orezavani: clipProjectable podle z >= 0"; File = $clip; Edits = @(
        @{ Old = 'return w > kClipMinW && (z + w) >= 0.0f;'
           New = 'return w > kClipMinW && z >= 0.0f;' }) },

    @{ Name = "orezavani: vrchol z rezu nese klic puvodniho"; File = $clip; Edits = @(
        @{ Old = 'r.key = kClipKeyGenerated;'
           New = 'r.key = a.key;' }) },

    @{ Name = "shadery: Textured bez perspektivni korekce"; File = $shaderTextured; Edits = @(
        @{ Old = 'float u = px.uOverW * w;'
           New = 'float u = px.uOverW;' }) },

    @{ Name = "shadery: Textured neopakuje zaporne u"; File = $shaderTextured; Edits = @(
        @{ Old = 'u -= float(int(u));
            if (u < 0.0f)
            {
                u += 1.0f;
            }'
           New = 'u -= float(int(u));' }) },

    @{ Name = "shadery: Bilinear neopakuje zaporne v"; File = $shaderBilinear; Edits = @(
        @{ Old = 'v -= float(int(v));
            if (v < 0.0f)
            {
                v += 1.0f;
            }'
           New = 'v -= float(int(v));' }) },

    @{ Name = "shadery: Aniso neopakuje zaporne u"; File = $shaderAniso; Edits = @(
        @{ Old = 'u -= float(int(u));
            if (u < 0.0f)
            {
                u += 1.0f;
            }'
           New = 'u -= float(int(u));' }) },

    @{ Name = "shadery: TexturedLit neopakuje zaporne v"; File = $texturedLit; Edits = @(
        @{ Old = 'v -= float(int(v));
            if (v < 0.0f)
            {
                v += 1.0f;
            }'
           New = 'v -= float(int(v));' }) },

    @{ Name = "shadery: Aniso vybira jednu uroven pro obe osy"; File = $shaderAniso; Edits = @(
        @{ Old = 'log2FloorClamped(footprintV, uni.levelsV - 1)'
           New = 'log2FloorClamped(footprintU, uni.levelsV - 1)' }) },

    @{ Name = "shadery: TexturedLit vybira jednu uroven pro obe osy"; File = $texturedLit; Edits = @(
        @{ Old = 'log2FloorClamped(footprintV, uni.levelsV - 1)'
           New = 'log2FloorClamped(footprintU, uni.levelsV - 1)' }) },

    @{ Name = "shadery: Aniso pocita stopu bez derivace 1/w"; File = $shaderAniso; Edits = @(
        @{ Old = 'const float dudx = w * (ctx.aGx - u * ctx.cGx);'
           New = 'const float dudx = w * ctx.aGx;' }) },

    @{ Name = "shadery: TexturedLit pocita stopu bez derivace 1/w"; File = $texturedLit; Edits = @(
        @{ Old = 'const float dudx = w * (ctx.aGx - u * ctx.cGx);'
           New = 'const float dudx = w * ctx.aGx;' }) },

    @{ Name = "shadery: zvetsena textura vybere nejhrubsi uroven"; File = $fragmentShader; Edits = @(
        @{ Old = '        if (e <= 0)
        {
            return 0;
        }'
           New = '' }) },

    @{ Name = "shadery: bilinear bez posunu na stred texelu"; File = $fragmentShader; Edits = @(
        @{ Old = 'const float fx = u * float(levelWidth) - 0.5f;'
           New = 'const float fx = u * float(levelWidth);' }) },

    @{ Name = "shadery: bilinear na okraji natahuje misto opakovani"; File = $fragmentShader; Edits = @(
        @{ Old = 'x1 = 0;'
           New = 'x1 = levelWidth - 1;' }) },

    @{ Name = "shadery: prohozene radky tabulky (Textured a Bilinear)"; File = $rasterizer; Edits = @(
        @{ Old = '&rasterizeTriangleT<Wrap<ShaderTextured>>,
                &rasterizeTriangleT<Wrap<ShaderTexturedBilinear>>,'
           New = '&rasterizeTriangleT<Wrap<ShaderTexturedBilinear>>,
                &rasterizeTriangleT<Wrap<ShaderTextured>>,' }) },

    @{ Name = "textury: prumer texelu pretece do sousedniho kanalu"; File = $ripMap; Edits = @(
        @{ Old = '(((a ^ b) & 0xFEFEFEFEu) >> 1)'
           New = '((a ^ b) >> 1)' }) },

    @{ Name = "textury: puleni sirky bere jen levy texel"; File = $ripMap; Edits = @(
        @{ Old = 'd[x] = avgARGB(s[2 * x], s[2 * x + 1]);'
           New = 'd[x] = s[2 * x];' }) },

    @{ Name = "textury: puleni vysky bere jen horni radek"; File = $ripMap; Edits = @(
        @{ Old = 'const uint32_t row1 = (srcHeight == 1) ? 0u : 2 * y + 1;'
           New = 'const uint32_t row1 = (srcHeight == 1) ? 0u : 2 * y;' }) },

    @{ Name = "textury: uroven muze mit nulovy rozmer"; File = $ripMap; Edits = @(
        @{ Old = 'return s > 0 ? s : 1u;'
           New = 'return s;' }) },

    @{ Name = "textury: odstin hloubky v SSE2 zaokrouhluje jinak nez skalar"; File = $depthToGray; Edits = @(
        @{ Old = 'const __m128i v = _mm_cvttps_epi32(g);'
           New = 'const __m128i v = _mm_cvtps_epi32(g);' }) },

    @{ Name = "matematika: soucin matic v opacnem poradi"; File = $mtx4; Edits = @(
        @{ Old = 'mulInto(data, m.data, product.data);'
           New = 'mulInto(m.data, data, product.data);' }) },

    @{ Name = "matematika: Perspective mapuje near na 0 (Direct3D)"; File = $mtx4; Edits = @(
        @{ Old = '0, 0, (farZ + nearZ) / depth, (2 * farZ * nearZ) / depth,'
           New = '0, 0, farZ / depth, (farZ * nearZ) / depth,' }) },

    @{ Name = "matematika: Perspective nasobi pomerem stran"; File = $mtx4; Edits = @(
        @{ Old = 'const float scaleX = scaleY / aspect;
        const float depth = nearZ - farZ;
        return Mtx4(
            scaleX, 0, 0, 0,
            0, scaleY, 0, 0,
            0, 0, (farZ'
           New = 'const float scaleX = scaleY * aspect;
        const float depth = nearZ - farZ;
        return Mtx4(
            scaleX, 0, 0, 0,
            0, scaleY, 0, 0,
            0, 0, (farZ' }) },

    @{ Name = "matematika: RotationY na druhou stranu"; File = $mtx4; Edits = @(
        @{ Old = '            c, 0, s, 0,
            0, 1, 0, 0,
            -s, 0, c, 0,'
           New = '            c, 0, -s, 0,
            0, 1, 0, 0,
            s, 0, c, 0,' }) },

    @{ Name = "matematika: LookAt se zrcadlenou osou X"; File = $mtx4; Edits = @(
        @{ Old = 'Vec4::normalize(Vec4::cross(forward, up));'
           New = 'Vec4::normalize(Vec4::cross(up, forward));' }) },

    @{ Name = "matematika: sum s periodou neopakuje svislou osu"; File = $valueNoise; Edits = @(
        @{ Old = 'x1 %= period;
            y1 %= period;'
           New = 'x1 %= period;' }) },

    @{ Name = "matematika: sum periodu ignoruje"; File = $valueNoise; Edits = @(
        @{ Old = 'if (period > 0)'
           New = 'if (false)' }) },

    @{ Name = "matematika: sum prohazuje osy vah"; File = $valueNoise; Edits = @(
        @{ Old = 'const float tx = smoothstep01(x - floorX);'
           New = 'const float tx = smoothstep01(y - floorY);' }) },

    @{ Name = "matematika: vektorovy soucin opacne"; File = $vec4; Edits = @(
        @{ Old = 'a.x * b.y - a.y * b.x,'
           New = 'a.y * b.x - a.x * b.y,' }) },

    @{ Name = "matematika: Slerp kvaternionu dlouhou cestou"; File = $quaternion; Edits = @(
        @{ Old = 'if (dot < 0.0f)'
           New = 'if (false)' }) },

    @{ Name = "matematika: Slerp blizkych orientaci neinterpoluje slozku y"; File = $quaternion; Edits = @(
        @{ Old = 'a.y + t * (end.y - a.y),'
           New = 'a.y,' }) },

    @{ Name = "matematika: soucin kvaternionu v opacnem poradi"; File = $quaternion; Edits = @(
        @{ Old = 'w * q.x + x * q.w + y * q.z - z * q.y,'
           New = 'w * q.x + x * q.w - y * q.z + z * q.y,' }) },

    @{ Name = "matematika: toMatrix transponovana"; File = $quaternion; Edits = @(
        @{ Old = '2 * (xy + wz), 1 - 2 * (xx + zz), 2 * (yz - wx), 0,'
           New = '2 * (xy - wz), 1 - 2 * (xx + zz), 2 * (yz + wx), 0,' }) },

    @{ Name = "matematika: rotateY kvaternionu v lokalnich osach"; File = $quaternion; Edits = @(
        @{ Old = '*this = RotationY(angle) * (*this);'
           New = '*this = (*this) * RotationY(angle);' }) },

    @{ Name = "config: zbytek za celym cislem projde"; File = $appConfig; Edits = @(
        @{ Old = 'if (result.ec != std::errc{} || result.ptr != end)'
           New = 'if (result.ec != std::errc{} || (std::is_floating_point_v<Number> && result.ptr != end))' }) },

    @{ Name = "config: desetinna carka projde jako cele cislo"; File = $appConfig; Edits = @(
        @{ Old = 'if (result.ec != std::errc{} || result.ptr != end)'
           New = 'if (result.ec != std::errc{} || (std::is_integral_v<Number> && result.ptr != end))' }) },

    @{ Name = "config: BOM na zacatku se neodstrani"; File = $appConfig; Edits = @(
        @{ Old = 'line.erase(0, 3);'
           New = '' }) },

    @{ Name = "config: strednik neni komentar"; File = $appConfig; Edits = @(
        @{ Old = 'line.find_first_of("#;")'
           New = 'line.find_first_of("#")' }) },

    @{ Name = "config: NaN projde orezem"; File = $appConfig; Edits = @(
        @{ Old = 'const bool belowRange = !(value >= lowest);'
           New = 'const bool belowRange = value < lowest;' },
        @{ Old = 'const bool aboveRange = !(value <= highest);'
           New = 'const bool aboveRange = value > highest;' }) },

    @{ Name = "config: farZ 0 se oreze"; File = $appConfig; Edits = @(
        @{ Old = 'if (farZ != 0.0f)'
           New = 'if (true)' }) },

    @{ Name = "config: farZ se neoreze podle nearZ"; File = $appConfig; Edits = @(
        @{ Old = 'clampFloat(farZ, nearZ * 2.0f, 1000000.0f, "farZ");'
           New = 'clampFloat(farZ, 0.0f, 1000000.0f, "farZ");' }) },

    @{ Name = "config: meritko sveta bez horni meze"; File = $appConfig; Edits = @(
        @{ Old = 'clampUint(worldScale, 1u, WorldParams::kScaleMax, "world scale");'
           New = 'clampUint(worldScale, 1u, 1000u, "world scale");' }) },

    @{ Name = "config: loadOrCreate prepise existujici soubor"; File = $appConfig; Edits = @(
        @{ Old = 'cfg.parse(in, path);'
           New = 'cfg.parse(in, path); in.close(); cfg.save(path);' }) },

    # na Windows s ANSI strankou 65001 (UTF-8) je tahle mutace totozna s puvodnim kodem
    @{ Name = "config: soubor se otevre v ANSI kodove strance"; File = $appConfig; Edits = @(
        @{ Old = 'std::ofstream out(GLibpp::Core::pathFromUtf8(path), std::ios::trunc);'
           New = 'std::ofstream out(path, std::ios::trunc);' }) },

    @{ Name = "backend: kresli se i do hloubkoveho targetu (Chyba-17)"; File = $backendDib; Edits = @(
        @{ Old = 'return t && t->isColorUsable() ? t : nullptr;'
           New = 'return t;' }) },

    @{ Name = "backend: dynamicka textura se nevzorkuje"; File = $residencyDib; Edits = @(
        @{ Old = 'view.pixels = image->framebuffer;'
           New = '' }) },

    @{ Name = "smycka: rozpracovany snimek se pred zmenou rozmeru neukaze"; File = $renderer; Edits = @(
        @{ Old = 'presenter.show(backend.pendingFrame());'
           New = '' }) },

    @{ Name = "smycka: rozpracovany snimek se vyzvedne kazdy snimek"; File = $renderer; Edits = @(
        @{ Old = 'if (ResizeRequest rq; control.links.resizeRequest.consume(rq) && '
           New = 'presenter.show(backend.pendingFrame());
                if (ResizeRequest rq; control.links.resizeRequest.consume(rq) && ' }) },

    @{ Name = "smycka: rozpracovany snimek az po zmene rozmeru"; File = $renderer; Edits = @(
        @{ Old = 'presenter.show(backend.pendingFrame());'
           New = '' },
        @{ Old = 'if (pipeline.resize(rq.width, rq.height))'
           New = 'const bool resized = pipeline.resize(rq.width, rq.height);
                    presenter.show(backend.pendingFrame());
                    if (resized)' }) },

    @{ Name = "prezenter: neuspech GDI se nepozna"; File = $presenterGdi; Edits = @(
        @{ Old = 'image.pixels, &info, DIB_RGB_COLORS) != 0;'
           New = 'image.pixels, &info, DIB_RGB_COLORS) >= 0;' }) },

    @{ Name = "smycka: hotovy snimek se neukaze"; File = $renderer; Edits = @(
        @{ Old = 'presenter.show(picture);'
           New = '(void)picture;' }) },

    @{ Name = "smycka: se stropem se ceka jen na jedno obnoveni obrazovky"; File = $renderer; Edits = @(
        @{ Old = 'if (!presenter.waitForDisplay(syncEvery))'
           New = 'if (!presenter.waitForDisplay(1))' }) },

    @{ Name = "smycka: frekvence obrazovky se nezjisti"; File = $renderer; Edits = @(
        @{ Old = 'compositionsPerFrame(presenter.refreshHz(), settings.fpsLimit)'
           New = 'compositionsPerFrame(0.0, settings.fpsLimit)' }) },

    @{ Name = "smycka: bez obrazovky se takt nedrzi"; File = $renderer; Edits = @(
        @{ Old = 'if (!presenter.waitForDisplay(syncEvery))'
           New = 'if (presenter.waitForDisplay(syncEvery) && false)' }) },

    @{ Name = "smycka: bez obrazovky se strop nahradi frekvenci logiky"; File = $renderer; Edits = @(
        @{ Old = 'limited ? timerLimit : timerSyncV'
           New = 'timerSyncV' }) },

    @{ Name = "smycka: na obrazovku se ceka i bez vsync"; File = $renderer; Edits = @(
        @{ Old = 'if (settings.vsync)'
           New = 'if (true)' }) },

    @{ Name = "smycka: titulek se neposle"; File = $renderer; Edits = @(
        @{ Old = 'if (control.links.postTitle)
                    {
                        control.links.postTitle(frameTitle(title).text);
                    }'
           New = '(void)title;' }) },

    @{ Name = "backend: textura se vyda jako hotovy obraz"; File = $backendDib; Edits = @(
        @{ Old = 'if (!target || target->isShaderResource())'
           New = 'if (!target)' }) },

    @{ Name = "backend: hotovy obraz ma prohozeny rozmer"; File = $backendDib; Edits = @(
        @{ Old = 'return { target->framebuffer, target->descriptor.width, target->descriptor.height };'
           New = 'return { target->framebuffer, target->descriptor.height, target->descriptor.width };' }) },

    @{ Name = "prezenter: obraz je vzhuru nohama"; File = $presenterGdi; Edits = @(
        @{ Old = 'biHeight = -static_cast<LONG>(image.height);'
           New = 'biHeight = static_cast<LONG>(image.height);' }) },

    @{ Name = "backend: hloubka jineho rozmeru se navaze"; File = $backendDib; Edits = @(
        @{ Old = 'return d && d->isDepthUsable() && d->pixelCount() == color.pixelCount()
                && d->descriptor.width == color.descriptor.width ? d : nullptr;'
           New = 'return d && d->isDepthUsable() ? d : nullptr;' }) },

    @{ Name = "backend: hloubka se srovna jen podle poctu pixelu"; File = $backendDib; Edits = @(
        @{ Old = '
                && d->descriptor.width == color.descriptor.width ? d'
           New = '? d' }) },

    @{ Name = "utf8: kod nad U+10FFFF projde"; File = $utf8; Edits = @(
        @{ Old = 'code > 0x10FFFF'
           New = 'false' }) },

    @{ Name = "kontrakt: hloubkovy target se navaze jako framebuffer (Chyba-17)"; File = $submit; Edits = @(
        @{ Old = 'if (isDepthFormat(backend.targetGet(h).descriptor.format) == wantsDepth) [[likely]]
                    {
                        return h;
                    }'
           New = 'return h;' }) },

    @{ Name = "kontrakt: prohozene hlaseni druhu targetu"; File = $submit; Edits = @(
        @{ Old = 'wantsDepth ? SubmitMisuse::ColorAsDepthbuffer : SubmitMisuse::DepthAsFramebuffer'
           New = 'wantsDepth ? SubmitMisuse::DepthAsFramebuffer : SubmitMisuse::ColorAsDepthbuffer' }) },

    @{ Name = "rasterizace: obalka pred levy okraj"; File = $rasterizer; Edits = @(
        @{ Old = 'const int bxMin = std::max(0, static_cast<int>(std::floor(minX - 0.5f)));'
           New = 'const int bxMin = static_cast<int>(std::floor(minX - 0.5f));' }) },

    @{ Name = "rasterizace: drateny trojuhelnik se i vyplni"; File = $rasterizer; Edits = @(
        @{ Old = 'drawLine(target, lx2, ly2, lx0, ly0, color);
                return;'
           New = 'drawLine(target, lx2, ly2, lx0, ly0, color);' }) },

    @{ Name = "shadery: uroven bez horni meze"; File = $fragmentShader; Edits = @(
        @{ Old = 'return (uint32_t(e) < maxLevel) ? uint32_t(e) : maxLevel;'
           New = 'return uint32_t(e);' }) },

    @{ Name = "matematika: FromEuler s opacnym poradim os"; File = $quaternion; Edits = @(
        @{ Old = 'q.x = sinRoll * cosPitch * cosYaw - cosRoll * sinPitch * sinYaw;'
           New = 'q.x = sinRoll * cosPitch * cosYaw + cosRoll * sinPitch * sinYaw;' }) },

    @{ Name = "matematika: determinant s prehozenym znamenkem clenu"; File = $mtx4; Edits = @(
        @{ Old = 'm[2] * (m[4] * (m[9] * m[15] - m[11] * m[13]) -'
           New = 'm[2] * (m[4] * (m[9] * m[15] + m[11] * m[13]) -' }) },

    @{ Name = "mys: zaporna svisla poloha prepise vodorovnou"; File = $mouse; Edits = @(
        @{ Old = '| static_cast<uint32_t>(y);'
           New = '| static_cast<uint64_t>(y);' }) },

    @{ Name = "mys: wasPressed hlasi i drzene tlacitko"; File = $mouse; Edits = @(
        @{ Old = 'return m_buttons.wasPressed(static_cast<size_t>(button));'
           New = 'return m_buttons.isDown(static_cast<size_t>(button));' }) },

    @{ Name = "volant prenos: kratky stisk mezi kroky se ztrati"; File = $controllerState; Edits = @(
        @{ Old = 'const bool pressedMeanwhile = received.pressCount[i] != m_frozen.pressCount[i];'
           New = 'const bool pressedMeanwhile = false;' }) },
    @{ Name = "volant prenos: nova session nezahodi minuly stav"; File = $controllerState; Edits = @(
        @{ Old = 'else if (!m_frozen.readable || received.session != m_frozen.session)'
           New = 'else if (!m_frozen.readable)' }) },
    @{ Name = "volant prenos: necitelny snimek hlasi tlacitka"; File = $controllerState; Edits = @(
        @{ Old = 'if (!received.readable)'
           New = 'if (false)' }) },
    @{ Name = "volant prenos: update neposune predchozi stav tlacitek"; File = $controllerState; Edits = @(
        @{ Old = 'm_previous = m_current;
                for (size_t i = 0;'
           New = 'for (size_t i = 0;' }) },
    @{ Name = "volant prenos: necitelny snimek hlasi identitu"; File = $controllerState; Edits = @(
        @{ Old = 'return m_frozen.readable ? m_frozen.id : DeviceId{};'
           New = 'return m_frozen.id;' }) },
    @{ Name = "volant prenos: isHeld hlasi i zapamatovany stisk"; File = $controllerState; Edits = @(
        @{ Old = 'return m_frozen.readable && m_frozen.isDown(index);'
           New = 'return isDown(index);' }) },
    @{ Name = "volant snimek: citac stisku roste i pri drzeni"; File = $controllerState; Edits = @(
        @{ Old = 'if (is && !was)'
           New = 'if (is)' }) },
    @{ Name = "volant pedal: obracena orientace klidu"; File = $axisMapping; Edits = @(
        @{ Old = 'restAtMax ? (1.0f - axis) * 0.5f : (axis + 1.0f) * 0.5f'
           New = 'restAtMax ? (axis + 1.0f) * 0.5f : (1.0f - axis) * 0.5f' }) },
    @{ Name = "volant pedal: zdvih se mezi pasmy neroztahne"; File = $axisMapping; Edits = @(
        @{ Old = 'return (travel - kPedalRestBand) / (1.0f - kPedalRestBand - kPedalFullBand);'
           New = 'return travel;' }) },
    @{ Name = "volant pedal: chybi plne pasmo"; File = $axisMapping; Edits = @(
        @{ Old = '        if (travel >= 1.0f - kPedalFullBand)
        {
            return 1.0f;
        }'
           New = '' }) },
    @{ Name = "volant osa: normalizace vraci 0..1 misto -1..1"; File = $axisMapping; Edits = @(
        @{ Old = 'return static_cast<float>(t * 2.0 - 1.0);'
           New = 'return static_cast<float>(t);' }) },
    @{ Name = "volant profily: G27 se hlasi ID G29"; File = $wheelProfiles; Edits = @(
        @{ Old = 'DeviceId{ 0x046D, 0xC29B },'
           New = 'DeviceId{ 0x046D, 0xC24F },' }) },
    @{ Name = "volant profily: findWheelProfile vrati prvni profil vzdy"; File = $wheelProfiles; Edits = @(
        @{ Old = 'if (p.id == id)
            {
                return &p;
            }'
           New = 'return &p;' }) },
    @{ Name = "volant: dva sloty kulisy naraz davaji prevod"; File = $racingWheel; Edits = @(
        @{ Old = 'return count == 1 ? found : 0;'
           New = 'return count >= 1 ? found : 0;' }) },
    @{ Name = "volant: kulisa podle zapamatovaneho stisku misto polohy"; File = $racingWheel; Edits = @(
        @{ Old = 'if (m_device.isHeld(m_profile->gearButtons[slot]))'
           New = 'if (m_device.isDown(m_profile->gearButtons[slot]))' }) },
    @{ Name = "volant: zpatecka se hlasi jako prvni prevod"; File = $racingWheel; Edits = @(
        @{ Old = 'found = (slot == 0) ? -1 : static_cast<int>(slot);'
           New = 'found = (slot == 0) ? 1 : static_cast<int>(slot);' }) },
    @{ Name = "volant: prohozena padla"; File = $racingWheel; Edits = @(
        @{ Old = 'case WheelButton::ShiftUp:   return m_profile->shiftUp;'
           New = 'case WheelButton::ShiftUp:   return m_profile->shiftDown;' }) },
    @{ Name = "volant: brzda cte osu plynu"; File = $racingWheel; Edits = @(
        @{ Old = 'return pedal(m_profile ? &m_profile->brake : nullptr);'
           New = 'return pedal(m_profile ? &m_profile->throttle : nullptr);' }) },
    @{ Name = "volant sezeni: citelne hned po otevreni"; File = $controllerSession; Edits = @(
        @{ Old = 'if (m_open && events.deviceSignalled)'
           New = 'if (m_open)' }) },
    @{ Name = "volant sezeni: popredi okna se ignoruje"; File = $controllerSession; Edits = @(
        @{ Old = 'const bool readable = m_open && m_hasReading && m_focused;'
           New = 'const bool readable = m_open && m_hasReading;' }) },
    @{ Name = "volant sezeni: session neroste"; File = $controllerSession; Edits = @(
        @{ Old = '            if (readable && !m_sample.readable)
            {
                ++m_sample.session;
            }'
           New = '' }) },
    @{ Name = "volant sezeni: nove zarizeni se otevre bez zavreni stareho"; File = $controllerSession; Edits = @(
        @{ Old = '            if (m_open && !order.empty())
            {
                closeDevice();
            }'
           New = '' }) },
    @{ Name = "volant sezeni: nepreferovane zarizeni se nevymeni"; File = $controllerSession; Edits = @(
        @{ Old = 'if (!holdsPreferred() && now >= m_scanAt)'
           New = 'if (!m_open && now >= m_scanAt)' }) },
    @{ Name = "volant sezeni: po ztrate se nehleda znovu"; File = $controllerSession; Edits = @(
        @{ Old = 'm_scanAt = now + kLostRetrySeconds;'
           New = '' }) },
    @{ Name = "volant sezeni: hledani se neopakuje"; File = $controllerSession; Edits = @(
        @{ Old = 'm_scanAt = now + kScanRetrySeconds;'
           New = 'm_scanAt = kNever;' }) },
    @{ Name = "volant sezeni: vyber ignoruje preferenci"; File = $controllerSession; Edits = @(
        @{ Old = 'if (m_preferred(found[i].id))'
           New = 'if (false)' }) },
    @{ Name = "volant sezeni: s preferovanym zarizenim zustane naplanovane hledani (vlakno se toci)"; File = $controllerSession; Edits = @(
        @{ Old = '            if (holdsPreferred())
            {
                m_scanAt = kNever;
                m_scanRetryPending = false;
            }'
           New = '' }) },
    @{ Name = "volant sezeni: zmena zarizeni s otevrenym nepreferovanym se nehleda"; File = $controllerSession; Edits = @(
        @{ Old = 'if (!holdsPreferred())'
           New = 'if (!m_open)' }) },
    @{ Name = "volant sezeni: neozvane zarizeni se pri zmene nezkousi"; File = $controllerSession; Edits = @(
        @{ Old = '                if (m_open && !m_heard && !events.deviceSignalled)
                {
                    probeDevice(now);
                }'
           New = '' }) },
    @{ Name = "volant sezeni: zkusebni cteni udela zarizeni citelnym"; File = $controllerSession; Edits = @(
        @{ Old = 'loseDevice(now);
            }
        }'
           New = 'loseDevice(now);
            }
            else
            {
                m_hasReading = true;
            }
        }' }) },
    @{ Name = "volant sezeni: zanik zarizeni nezavre"; File = $controllerSession; Edits = @(
        @{ Old = '{
            if (m_open)
            {
                closeDevice();
            }'
           New = '{' }) },
    @{ Name = "volant sezeni: zanik nepublikuje necitelny snimek"; File = $controllerSession; Edits = @(
        @{ Old = '            m_sample.id = DeviceId{};
            m_out.publish(m_sample);'
           New = '            m_sample.id = DeviceId{};' }) },
    @{ Name = "volant sezeni: citelne i bez uspesneho cteni"; File = $controllerSession; Edits = @(
        @{ Old = 'const bool readable = m_open && m_hasReading && m_focused;'
           New = 'const bool readable = m_open && m_focused;' }) },
    @{ Name = "volant sezeni: opakovane hledani se nenaplanuje"; File = $controllerSession; Edits = @(
        @{ Old = 'm_scanRetryPending = true;'
           New = 'm_scanRetryPending = false;' }) },
    @{ Name = "volant sezeni: bez preferovaneho se otevrene zarizeni zavre a znovu otevre"; File = $controllerSession; Edits = @(
        @{ Old = '            if (m_open && !anyPreferred)
            {
                order.clear();
            }'
           New = '' }) },
    @{ Name = "volant prenos: necitelny snimek hlasi osy"; File = $controllerState; Edits = @(
        @{ Old = 'return (m_frozen.readable && i < kControllerAxisCount) ? m_frozen.axes[i] : 0.0f;'
           New = 'return (i < kControllerAxisCount) ? m_frozen.axes[i] : 0.0f;' }) },
    @{ Name = "volant DIJOYSTATE2: tlacitko podle libovolneho bitu"; File = $joyState; Edits = @(
        @{ Old = 'if (js.rgbButtons[b] & 0x80)'
           New = 'if (js.rgbButtons[b])' }) },
    @{ Name = "volant DIJOYSTATE2: chybejici osa se cte"; File = $joyState; Edits = @(
        @{ Old = ': 0.0f;
        }'
           New = ': Input::normalizeAxis(static_cast<int32_t>(raw[a]), -32768, 32767);
        }' }) },
    @{ Name = "logika: volant se pred krokem nezmrazi"; File = $logicPipeline; Edits = @(
        @{ Old = 'input.wheel.update();'
           New = '' }) },

    @{ Name = "hlaseni: plny buffer zahozena nepocita"; File = $log; Edits = @(
        @{ Old = '                    m_dropped.fetch_add(1, std::memory_order_relaxed);
'
           New = '' }) },
    @{ Name = "hlaseni: zapis do plneho prepise nejstarsi"; File = $log; Edits = @(
        @{ Old = 'if (diff == 0)'
           New = 'if (diff <= 0)' }) },
    @{ Name = "hlaseni: cteni uvolni misto pred zkopirovanim"; File = $log; Edits = @(
        @{ Old = '            out = slot.record;
'
           New = '' },
        @{ Old = '            slot.seq.store(nextRound - (m_readPos & kMask), std::memory_order_release);
'
           New = '            slot.seq.store(nextRound - (m_readPos & kMask), std::memory_order_release);
            out = slot.record;
' }) },
    @{ Name = "hlaseni: zapis zverejni pred dopsanim"; File = $log; Edits = @(
        @{ Old = '            LogRecord& record = slot->record;
            record.level = level;'
           New = '            LogRecord& record = slot->record;
            slot->seq.store(pos + 1 - (pos & kMask), std::memory_order_release);
            record.level = level;' },
        @{ Old = '            slot->seq.store(pos + 1 - (pos & kMask), std::memory_order_release);
            wake();'
           New = '            wake();' }) },
    @{ Name = "hlaseni: precteni misto neuvolni"; File = $log; Edits = @(
        @{ Old = 'slot.seq.store(nextRound - (m_readPos & kMask), std::memory_order_release);'
           New = 'slot.seq.store(m_readPos + 1 - (m_readPos & kMask), std::memory_order_release); (void)nextRound;' }) },
    @{ Name = "hlaseni: cteni nekontroluje, ze je hlaseni dopsane"; File = $log; Edits = @(
        @{ Old = '            if (seq != m_readPos + 1)
            {
                return false;
            }'
           New = '' }) },
    @{ Name = "hlaseni: oriznuti o jeden znak se neoznaci"; File = $log; Edits = @(
        @{ Old = 'record.truncated = static_cast<size_t>(length) >= LogRecord::kTextSize;'
           New = 'record.truncated = static_cast<size_t>(length) > LogRecord::kTextSize;' }) },
    @{ Name = "hlaseni: zapis neprobudi ctenare"; File = $log; Edits = @(
        @{ Old = '            slot->seq.store(pos + 1 - (pos & kMask), std::memory_order_release);
            wake();'
           New = '            slot->seq.store(pos + 1 - (pos & kMask), std::memory_order_release);' }) },
    @{ Name = "hlaseni: pripoji se i druhy ctenar"; File = $log; Edits = @(
        @{ Old = 'return !m_hasReader.exchange(true, std::memory_order_acq_rel);'
           New = 'm_hasReader.exchange(true, std::memory_order_acq_rel);
            return true;' }) },
    @{ Name = "hlaseni: Log::warning zapise jako chybu"; File = $log; Edits = @(
        @{ Old = 's_buffer.pushV(LogLevel::Warning, format, args);'
           New = 's_buffer.pushV(LogLevel::Error, format, args);' }) },
    @{ Name = "hlaseni: radek oriznuteho bez tecek"; File = $logWriter; Edits = @(
        @{ Old = '        if (record.truncated)
        {
            append("...", 3);
        }'
           New = '' }) },
    @{ Name = "hlaseni: zahozena se neohlasi"; File = $logWriter; Edits = @(
        @{ Old = 'if (const uint32_t dropped = m_buffer.takeDropped())'
           New = 'if (const uint32_t dropped = 0)' }) },
    @{ Name = "hlaseni: vyjimka z vystupu ukonci vypis"; File = $logWriter; Edits = @(
        @{ Old = 'emit(record.level, line, formatLogLine(record, line));'
           New = 'try
                {
                    m_sink(record.level, std::string_view(line, formatLogLine(record, line)));
                }
                catch (...)
                {
                    while (m_buffer.pop(record)) {}
                }' }) },
    @{ Name = "klavesy: numericke plus vede na minus"; File = $keymapWin32; Edits = @(
        @{ Old = '/* 0x6B */ Input::KEY_PLUS,'
           New = '/* 0x6B */ Input::KEY_MINUS,' }) },

    @{ Name = "klavesy: numericka 4 vede na 6"; File = $keymapWin32; Edits = @(
        @{ Old = '/* 0x64 */ Input::KEY_NUM4,'
           New = '/* 0x64 */ Input::KEY_NUM6,' }) },

    @{ Name = "klavesy: minus z hlavni casti chybi"; File = $keymapWin32; Edits = @(
        @{ Old = '/* 0xBD */ Input::KEY_MINUS,'
           New = '/* 0xBD */ Input::KEY_UNKNOWN,' }) },

    @{ Name = "klavesy: Q vede na jinou klavesu"; File = $keymapWin32; Edits = @(
        @{ Old = '/* 0x51 */ Input::KEY_Q,'
           New = '/* 0x51 */ Input::KEY_P,' }) },
    @{ Name = "klavesy: kod mimo tabulku se orizne na dolni bajt"; File = $keymapWin32; Edits = @(
        @{ Old = 'return vk < sizeof(KEYMAP) / sizeof(KEYMAP[0]) ? KEYMAP[vk] : Input::KEY_UNKNOWN;'
           New = 'return KEYMAP[vk & 0xFFu];' }) },
    # mez o jedna vedle (vk <= 256) tu mutaci nema: neprelozi se (static_assert
    # v KeymapWin32.h), takze ji hlida prekladac a skript by ji vykazal jako NEPLATNA

    # ---- chyby hry na hranici API (Stabilita-6): prehrani draw listu a uloziste ----
    @{ Name = "kontrakt: DrawMesh s cizim meshem se preda backendu"; File = $submit; Edits = @(
        @{ Old = 'if (!resources.meshIsValid(draw.mesh)) [[unlikely]]'
           New = 'if (draw.mesh == Assets::MESH_HANDLE_INVALID)' }) },
    @{ Name = "draw list: command zahodi material instance"; File = $drawCommand; Edits = @(
        @{ Old = 'instance.mesh, instance.material, instance.color, instance.motionPhase };'
           New = 'instance.mesh, Assets::MATERIAL_HANDLE_INVALID, instance.color, instance.motionPhase };' }) },
    @{ Name = "draw list: command zahodi odstin instance"; File = $drawCommand; Edits = @(
        @{ Old = 'instance.mesh, instance.material, instance.color, instance.motionPhase };'
           New = 'instance.mesh, instance.material, Core::Color::Grayscale(0.3f), instance.motionPhase };' }) },
    @{ Name = "kontrakt: cizi mesh v DrawMesh se nenahlasi"; File = $submit; Edits = @(
        @{ Old = '                    {
                        misuse(SubmitMisuse::UnknownMesh, draw.mesh);
                    }'
           New = '                        ;' }) },
    @{ Name = "kontrakt: hlasi se i DrawMesh bez meshe"; File = $submit; Edits = @(
        @{ Old = 'if (!(draw.mesh == Assets::MESH_HANDLE_INVALID))'
           New = 'if (true)' }) },
    @{ Name = "kontrakt: neznamy target se navaze"; File = $submit; Edits = @(
        @{ Old = '                misuse(kind, h);
                return TARGET_INVALID;'
           New = '                misuse(kind, h);
                return h;' }) },
    @{ Name = "kontrakt: neznamy target se nenahlasi"; File = $submit; Edits = @(
        @{ Old = '                misuse(kind, h);
                return TARGET_INVALID;'
           New = '                return TARGET_INVALID;' }) },
    @{ Name = "kontrakt: material s cizi texturou projde"; File = $resourceManager; Edits = @(
        @{ Old = 'const bool textureOk = isNoneOrValid(material.texture);'
           New = 'const bool textureOk = true;' }) },
    @{ Name = "kontrakt: zachyceni do nezname textury se nenahlasi"; File = $submit; Edits = @(
        @{ Old = '                    misuse(SubmitMisuse::UnknownCaptureTexture, texture);'
           New = '' }) },
    @{ Name = "kontrakt: zachyceni do staticke textury se nenahlasi"; File = $submit; Edits = @(
        @{ Old = '                    misuse(SubmitMisuse::StaticCaptureTexture, texture);'
           New = '' }) },
    @{ Name = "kontrakt: zachyceni do sebe se nenahlasi"; File = $submit; Edits = @(
        @{ Old = '                    misuse(SubmitMisuse::CaptureIntoItself, texture);'
           New = '' }) },
    @{ Name = "kontrakt: prehrani si nepamatuje, co nahlasilo"; File = $submit; Edits = @(
        @{ Old = '                    state.reported |= bit;'
           New = '' }) },
    @{ Name = "kontrakt: odpojeny target (INVALID) se hlasi jako chyba hry"; File = $submit; Edits = @(
        @{ Old = '                if (h == TARGET_INVALID)
                {
                    return h;
                }'
           New = '' }) },
    @{ Name = "kontrakt: material bez textury se odmitne"; File = $resourceManager; Edits = @(
        @{ Old = 'const bool textureOk = isNoneOrValid(material.texture);'
           New = 'const bool textureOk = textures.isValid(material.texture);' }) },
    @{ Name = "kontrakt: zachyceni do INVALID textury se hlasi jako chyba hry"; File = $submit; Edits = @(
        @{ Old = '                if (texture == Assets::TEXTURE_HANDLE_INVALID)
                {
                    return TARGET_INVALID;
                }'
           New = '' }) },
    @{ Name = "kontrakt: neznamy depth buffer se hlasi jako framebuffer"; File = $submit; Edits = @(
        @{ Old = 'r.drawingState.depthbufferHandle = r.checkedTarget(c.target.target, SubmitMisuse::UnknownDepthbuffer);'
           New = 'r.drawingState.depthbufferHandle = r.checkedTarget(c.target.target, SubmitMisuse::UnknownFramebuffer);' }) },
    @{ Name = "kontrakt: material se shaderem mimo vycet projde"; File = $resourceManager; Edits = @(
        @{ Old = 'shader < static_cast<uint32_t>(FragmentShaderId::Count)'
           New = '(shader, true)' }) },
    @{ Name = "kontrakt: material se shaderem Count projde"; File = $resourceManager; Edits = @(
        @{ Old = 'shader < static_cast<uint32_t>(FragmentShaderId::Count)'
           New = 'shader <= static_cast<uint32_t>(FragmentShaderId::Count)' }) },
    @{ Name = "kontrakt: registrace materialu po freeze projde"; File = $resourceManager; Edits = @(
        @{ Old = '            if (rejected(isFrozen(), Misuse::AfterFreeze, "materialRegister"))
            {
                return MATERIAL_HANDLE_INVALID;
            }'
           New = '' }) },
    @{ Name = "kontrakt: DrawMesh s cizim materialem se nakresli vychozim"; File = $submit; Edits = @(
        @{ Old = 'if (!(draw.material == Assets::MATERIAL_HANDLE_INVALID) && !resources.materialIsValid(draw.material)) [[unlikely]]'
           New = 'if (false)' }) },
    @{ Name = "kontrakt: vnorena straz po sobe assert zapne"; File = $contract; Edits = @(
        @{ Old = 'previous(detail::contractAssertsEnabled.exchange(false))'
           New = 'previous((detail::contractAssertsEnabled.store(false), true))' }) },
    @{ Name = "kontrakt: snimek nedrzi hlaseni pres snimky"; File = $framePipeline; Edits = @(
        @{ Old = '            Render::submitDrawList(backend, drawingState, drawList.begin(), drawList.end(),'
           New = '            submitState = {};
            Render::submitDrawList(backend, drawingState, drawList.begin(), drawList.end(),' }) },
    @{ Name = "kontrakt: registrace meshe po freeze projde"; File = $resourceManager; Edits = @(
        @{ Old = '            if (rejected(isFrozen(), Misuse::AfterFreeze, "meshRegister"))
            {
                return MESH_HANDLE_INVALID;
            }'
           New = '' }) },
    @{ Name = "kontrakt: registrace textury po freeze projde"; File = $resourceManager; Edits = @(
        @{ Old = '            if (rejected(isFrozen(), Misuse::AfterFreeze, "textureRegister"))
            {
                return TEXTURE_HANDLE_INVALID;
            }'
           New = '' }) },
    @{ Name = "kontrakt: DrawMesh bez materialu se odmitne"; File = $submit; Edits = @(
        @{ Old = 'if (!(draw.material == Assets::MATERIAL_HANDLE_INVALID) && !resources'
           New = 'if (!resources' }) },
    @{ Name = "kontrakt: neplatny mesh se zaregistruje (Registr-1)"; File = $resourceManager; Edits = @(
        @{ Old = '            if (rejected(!mesh.isValid(), Misuse::InvalidMeshData, "meshRegister"))
            {
                return MESH_HANDLE_INVALID;
            }'
           New = '' }) },
    @{ Name = "kontrakt: index rovny poctu vrcholu projde"; File = $mesh; Edits = @(
        @{ Old = 'if (index[i] >= vertexCount)'
           New = 'if (index[i] > vertexCount)' }) },
    @{ Name = "kontrakt: neuplny trojuhelnik projde"; File = $mesh; Edits = @(
        @{ Old = '        if (indices.size() % 3 != 0)
        {
            return false;
        }'
           New = '' }) },
    @{ Name = "kontrakt: spatny pocet UV projde"; File = $mesh; Edits = @(
        @{ Old = '        if (!uvs.empty() && uvs.size() != positions.size() * 2)
        {
            return false;
        }'
           New = '' }) },
    @{ Name = "backend: meshUpdate neprenese pozice"; File = $meshResidency; Edits = @(
        @{ Old = 'std::copy(mesh.positions.begin(), mesh.positions.end(), positionData.begin() + range->vertexOffset);'
           New = '' }) },
    @{ Name = "backend: meshUpdate prenese i neoverene indexy"; File = $meshResidency; Edits = @(
        @{ Old = 'std::copy(mesh.positions.begin(), mesh.positions.end(), positionData.begin() + range->vertexOffset);'
           New = 'std::copy(mesh.positions.begin(), mesh.positions.end(), positionData.begin() + range->vertexOffset); std::copy(mesh.indices.begin(), mesh.indices.end(), indexData.begin() + range->indexOffset);' }) },
    @{ Name = "backend: neplatny mesh se nahraje (Registr-1)"; File = $guardedBackend; Edits = @(
        @{ Old = 'if (!mesh.isValid()) [[unlikely]]'
           New = 'if (false)' }) },
    @{ Name = "backend: meshUpdate hlida jen vetsi pocet vrcholu"; File = $meshResidency; Edits = @(
        @{ Old = 'if (!range || mesh.positions.size() != range->vertexCount)'
           New = 'if (!range || mesh.positions.size() > range->vertexCount)' }) },
    @{ Name = "backend: neplatny mesh pri nahrani se nenahlasi"; File = $guardedBackend; Edits = @(
        @{ Old = 'Core::Log::error("backend: mesh %u/%u ma neplatna data'
           New = 'Core::Log::debug("backend: mesh %u/%u ma neplatna data' }) },
    @{ Name = "backend: meshUpdate nehlida pocet vrcholu"; File = $meshResidency; Edits = @(
        @{ Old = 'if (!range || mesh.positions.size() != range->vertexCount)'
           New = 'if (!range)' }) },
    @{ Name = "kontrakt: neplatna textura projde"; File = $resourceManager; Edits = @(
        @{ Old = '            if (rejected(!texture.isValid(), Misuse::InvalidTextureData, "textureRegister"))
            {
                return TEXTURE_HANDLE_INVALID;
            }'
           New = '' }) },
    @{ Name = "kontrakt: uloziste hlasi kazde poruseni"; File = $resourceManager; Edits = @(
        @{ Old = 'if ((reported.fetch_or(bit, std::memory_order_relaxed) & bit) == 0)'
           New = 'if (true)' }) },
    @{ Name = "kontrakt: freeze registraci nezakaze"; File = $resourceManager; Edits = @(
        @{ Old = 'frozen.store(true, std::memory_order_release);'
           New = '' }) },

    # ---- plny draw list (Stabilita-5): DrawList a FramePipeline ----
    @{ Name = "draw list: preteceni se nezapocita"; File = $drawCommand; Edits = @(
        @{ Old = '                ++droppedCount;'
           New = '' }) },
    @{ Name = "draw list: reset nevynuluje zahozene"; File = $drawCommand; Edits = @(
        @{ Old = 'count = 0;
            droppedCount = 0;'
           New = 'count = 0;' }) },
    @{ Name = "draw list: plny seznam zapise o jeden command navic"; File = $drawCommand; Edits = @(
        @{ Old = 'if (count >= cap)'
           New = 'if (count > cap)' }) },
    @{ Name = "kontrakt: assert porusenych kontraktu vychozi vypnuty"; File = $contract; Edits = @(
        @{ Old = 'inline std::atomic<bool> contractAssertsEnabled{ true };'
           New = 'inline std::atomic<bool> contractAssertsEnabled{ false };' }) },
    @{ Name = "kontrakt: straz testu assert nevrati"; File = $contract; Edits = @(
        @{ Old = '
        ~ScopedContractAssertsOff()
        {
            detail::contractAssertsEnabled.store(previous);
        }
'
           New = '        ~ScopedContractAssertsOff() {}' }) },
    @{ Name = "kontrakt: assert s obracenou podminkou vypnuti"; File = $contract; Edits = @(
        @{ Old = 'assert(((cond) || !::GLibpp::Core::contractAssertsEnabled()) && msg)'
           New = 'assert(((cond) || ::GLibpp::Core::contractAssertsEnabled()) && msg)' }) },
    @{ Name = "snimek: hlaseni preteceni uvadi velikost misto zahozenych"; File = $framePipeline; Edits = @(
        @{ Old = 'drawList.capacity(), drawList.dropped());'
           New = 'drawList.capacity(), drawList.size());' }) },
    @{ Name = "snimek: preteceni draw listu se nenahlasi"; File = $framePipeline; Edits = @(
        @{ Old = 'if (drawList.dropped() > 0 && !overflowReported)'
           New = 'if (false)' }) },
    @{ Name = "snimek: preteceni draw listu se hlasi kazdy snimek"; File = $framePipeline; Edits = @(
        @{ Old = '                overflowReported = true;'
           New = '' }) },
    @{ Name = "snimek: hlasi se i plny, ale nepreteceny draw list"; File = $framePipeline; Edits = @(
        @{ Old = 'if (drawList.dropped() > 0 && !overflowReported)'
           New = 'if (drawList.size() >= drawList.capacity() && !overflowReported)' }) },

    # ---- selhani backendu (Chyba-3): GuardedBackend a FramePipeline ----
    @{ Name = "selhani: targetCreate vyjimku spolkne"; File = $guardedBackend; Edits = @(
        @{ Old = 'return backend.targetCreate(descriptor);'
           New = 'try { return backend.targetCreate(descriptor); } catch (...) { return TARGET_INVALID; }' }) },
    @{ Name = "selhani: targetResize pusti vyjimku ven"; File = $guardedBackend; Edits = @(
        @{ Old = 'catch (const std::exception& e)
            {
                reportRuntimeFailure(failing, resizeOperation(operation, width, height).text, e.what());'
           New = 'catch (const std::exception&)
            {
                throw;' }) },
    @{ Name = "selhani: targetResize selhani nenahlasi"; File = $guardedBackend; Edits = @(
        @{ Old = 'catch (const std::exception& e)
            {
                reportRuntimeFailure(failing, resizeOperation(operation, width, height).text, e.what());
            }'
           New = 'catch (const std::exception&) {}' }) },
    @{ Name = "selhani: targetResize pusti jinou nez std vyjimku ven"; File = $guardedBackend; Edits = @(
        @{ Old = '            catch (...)
            {
                reportRuntimeFailure(failing, resizeOperation(operation, width, height).text, "neznama vyjimka");
            }'
           New = '' }) },
    @{ Name = "selhani: hlaseni o zmene rozmeru bez rozmeru"; File = $guardedBackend; Edits = @(
        @{ Old = '"%s na %u x %u"'
           New = '"%s"' }) },
    @{ Name = "selhani: drawMesh pusti jinou nez std vyjimku ven"; File = $guardedBackend; Edits = @(
        @{ Old = '            catch (...)
            {
                reportRuntimeFailure(drawFailing, "drawMesh", "neznama vyjimka");
            }'
           New = '' }) },
    @{ Name = "selhani: drawMeshBatch pusti jinou nez std vyjimku ven"; File = $guardedBackend; Edits = @(
        @{ Old = '            catch (...)
            {
                reportRuntimeFailure(drawFailing, "drawMeshBatch", "neznama vyjimka");
            }'
           New = '' }) },
    @{ Name = "selhani: uspesne drawMesh neukonci radu selhani"; File = $guardedBackend; Edits = @(
        @{ Old = 'backend.drawMesh(drawingState, h, transform, color, wiredFlag);
                if (drawFailing) [[unlikely]]
                {
                    drawFailing = false;   // bezna cesta jen cte, nezapisuje
                }'
           New = 'backend.drawMesh(drawingState, h, transform, color, wiredFlag);' }) },
    @{ Name = "selhani: uspesna davka neukonci radu selhani"; File = $guardedBackend; Edits = @(
        @{ Old = 'backend.drawMeshBatch(drawingState, h, items, count, wiredFlag);
                if (drawFailing) [[unlikely]]
                {
                    drawFailing = false;
                }'
           New = 'backend.drawMeshBatch(drawingState, h, items, count, wiredFlag);' }) },
    @{ Name = "selhani: snimek nevrati povedeny target na rozmer nepovedeneho"; File = $framePipeline; Edits = @(
        @{ Old = 'backend.targetResize(colorOk ? framebufferHandle : depthbufferHandle, oldWidth, oldHeight);'
           New = '' }) },
    @{ Name = "selhani: snimek vraci vzdy barevny target"; File = $framePipeline; Edits = @(
        @{ Old = 'backend.targetResize(colorOk ? framebufferHandle : depthbufferHandle, oldWidth, oldHeight);'
           New = 'backend.targetResize(framebufferHandle, oldWidth, oldHeight);' }) },
    @{ Name = "selhani: snimek pri selhani bere vysku viewportu jen z barevneho targetu"; File = $framePipeline; Edits = @(
        @{ Old = 'color.height < depth.height ? color.height : depth.height);'
           New = 'color.height);' }) },
    @{ Name = "selhani: uspech zmeny rozmeru neukonci radu selhani"; File = $guardedBackend; Edits = @(
        @{ Old = 'if (result != TARGET_INVALID)'
           New = 'if (false)' }) },
    @{ Name = "selhani: rada selhani se hlasi pokazde"; File = $guardedBackend; Edits = @(
        @{ Old = 'if (!failing)'
           New = 'if (true)' }) },
    @{ Name = "selhani: drawMesh pusti vyjimku ven"; File = $guardedBackend; Edits = @(
        @{ Old = 'catch (const std::exception& e)
            {
                reportRuntimeFailure(drawFailing, "drawMesh", e.what());'
           New = 'catch (const std::exception&)
            {
                throw;' }) },
    @{ Name = "selhani: drawMeshBatch pusti vyjimku ven"; File = $guardedBackend; Edits = @(
        @{ Old = 'catch (const std::exception& e)
            {
                reportRuntimeFailure(drawFailing, "drawMeshBatch", e.what());'
           New = 'catch (const std::exception&)
            {
                throw;' }) },
    @{ Name = "selhani: zachyceni sdili radu hlaseni s oknem"; File = $guardedBackend; Edits = @(
        @{ Old = 'return resizeReported(captureResizeFailing, "zachyceni: targetResize", target_h, width, height);'
           New = 'return resizeReported(resizeFailing, "zachyceni: targetResize", target_h, width, height);' }) },
    @{ Name = "zachyceni: nepovedena zmena rozmeru se zkousi kazdy snimek"; File = $submit; Edits = @(
        @{ Old = '                if (failed && failed->width == width && failed->height == height)
                {
                    return TARGET_INVALID;
                }'
           New = '' }) },
    @{ Name = "zachyceni: uspech nepovedeny pokus nezapomene"; File = $submit; Edits = @(
        @{ Old = '                else if (failed)
                {
                    *failed = {};
                }'
           New = '' }) },
    @{ Name = "zachyceni: nepovedeny pokus se nezapamatuje"; File = $submit; Edits = @(
        @{ Old = '                    *failed = { texture, width, height };'
           New = '' }) },
    @{ Name = "zachyceni: pamet selhani neni svazana s texturou"; File = $submit; Edits = @(
        @{ Old = 'if (f.texture == texture)'
           New = 'if (!(f.texture == Assets::TEXTURE_HANDLE_INVALID))' }) },
    @{ Name = "zachyceni: novy zaznam vzdy do prvniho mista"; File = $submit; Edits = @(
        @{ Old = 'if (CaptureFailure* empty = findCaptureFailure(Assets::TEXTURE_HANDLE_INVALID))
            {
                return *empty;
            }'
           New = 'return captureFailures[0];' }) },
    @{ Name = "selhani: kresleni a zmena rozmeru sdileji radu"; File = $guardedBackend; Edits = @(
        @{ Old = 'reportRuntimeFailure(drawFailing, "drawMesh", e.what());'
           New = 'reportRuntimeFailure(resizeFailing, "drawMesh", e.what());' }) },
    @{ Name = "selhani: snimek si prepise handle navratovou hodnotou"; File = $framePipeline; Edits = @(
        @{ Old = 'const bool depthOk = backend.targetResize(depthbufferHandle, width, height) != TARGET_INVALID;'
           New = 'const bool depthOk = (depthbufferHandle = backend.targetResize(depthbufferHandle, width, height)) != TARGET_INVALID;' }) },
    @{ Name = "selhani: snimek pri selhani nastavi viewport na novy rozmer"; File = $framePipeline; Edits = @(
        @{ Old = '            viewport.resize(color.width < depth.width ? color.width : depth.width,
                            color.height < depth.height ? color.height : depth.height);'
           New = '            viewport.resize(width, height);' }) },
    @{ Name = "selhani: snimek pri selhani bere viewport jen z barevneho targetu"; File = $framePipeline; Edits = @(
        @{ Old = 'viewport.resize(color.width < depth.width ? color.width : depth.width,'
           New = 'viewport.resize(color.width,' }) }
)

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$exe = Join-Path $repoRoot "x64\$Config\GLibppTests.exe"
$utf8 = New-Object System.Text.UTF8Encoding $false   # BOM zustava soucasti textu, bajty se nemeni

# Zapis souboru, ktery chvili zkousi znovu, kdyz ho prave drzi jiny proces
# (antivir, IDE, ctenar): bez toho by jeden okamzik zamku nechal zdrojak
# zmutovany az do dalsiho spusteni skriptu.
function Write-BytesRetry([string]$path, [byte[]]$bytes) {
    for ($attempt = 1; ; $attempt++) {
        try { [System.IO.File]::WriteAllBytes($path, $bytes); return }
        catch [System.IO.IOException] {
            if ($attempt -ge 50) { throw }
            Start-Sleep -Milliseconds 100
        }
    }
}

# Cteni, ktere nebrani jinemu procesu v zapisu (pro -Check vedle plneho behu).
function Read-BytesShared([string]$path) {
    $share = [System.IO.FileShare]::ReadWrite -bor [System.IO.FileShare]::Delete
    $stream = [System.IO.File]::Open($path, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, $share)
    try {
        $bytes = New-Object byte[] $stream.Length
        $read = 0
        while ($read -lt $bytes.Length) { $read += $stream.Read($bytes, $read, $bytes.Length - $read) }
        return ,$bytes
    }
    finally { $stream.Dispose() }
}

function Get-Hash([byte[]]$bytes) {
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try { return [System.BitConverter]::ToString($sha.ComputeHash($bytes)) } finally { $sha.Dispose() }
}

# Zalohy ma kazdy pracovni strom vlastni: se spolecnou slozkou by beh v jednom
# worktree pri startu "obnovil" soubor, ktery ma prave zmutovany beh v jinem.
$treeId = (Get-Hash ([System.Text.Encoding]::UTF8.GetBytes($repoRoot.ToLowerInvariant()))).Replace("-", "").Substring(0, 12)
$backupDir = Join-Path $env:TEMP "glibpp-mutace-$treeId"

# Zalohy z doby spolecne slozky (do 2026-12-22) nikdo neobnovi - aspon na ne upozornit
if (Test-Path (Join-Path $env:TEMP "glibpp-mutace\*.zaloha")) {
    Write-Output "POZOR: ve stare slozce $(Join-Path $env:TEMP 'glibpp-mutace') zbyly zalohy po prerusenem behu - zkontroluj zdrojaky (git diff)"
}

# Dva behy v jednom strome by si prepisovaly zdrojaky i zalohy: zamek drzi
# soubor otevreny bez sdileni, uvolni se s koncem procesu (i po padu).
$lock = $null
if (-not $Check) {
    New-Item -ItemType Directory -Force $backupDir | Out-Null
    try { $lock = [System.IO.File]::Open((Join-Path $backupDir "zamek"), "OpenOrCreate", "ReadWrite", "None") }
    catch [System.IO.IOException] {
        if (-not $List) { Write-Output "FAIL: v tomto pracovnim strome uz jeden beh mutaci bezi"; exit 1 }
    }
}

# Testy pisou docasne soubory pod pevnym jmenem do TEMP; soubezne behy (-Part)
# by si je prepisovaly a test by selhal bez chyby v kodu. Kazdy strom ma svou.
if ($lock) {
    $ownTemp = Join-Path $backupDir "temp"
    New-Item -ItemType Directory -Force $ownTemp | Out-Null
    $env:TEMP = $ownTemp
    $env:TMP = $ownTemp
}

# ---- zotaveni po prerusenem behu (pred cimkoli jinym, i pred -List) ----
# Zaloha, ktera tu zbyla, je puvodni obsah souboru. Obnovi se JEN tehdy, kdyz
# soubor porad obsahuje presne tu mutaci, kterou tam skript nechal - jinak by
# se prepsaly zmeny, ktere nekdo mezitim udelal. S -Check se vynecha: ten nic
# nemeni, a tak smi bezet i soubezne s plnym behem (zalohy patri jemu).
if ($lock) {
    foreach ($b in @(Get-ChildItem $backupDir -Filter "*.zaloha")) {
        $pathFile = $b.FullName + ".cesta"
        $hashFile = $b.FullName + ".mutovano"
        if (-not (Test-Path $pathFile) -or -not (Test-Path $hashFile)) {
            Write-Output "POZOR: neuplna zaloha $($b.FullName) - ponechana, zkontroluj rucne (git diff)"
            continue
        }
        $target = [System.IO.File]::ReadAllText($pathFile)
        $expected = [System.IO.File]::ReadAllText($hashFile)
        if ((Test-Path $target) -and ((Get-Hash ([System.IO.File]::ReadAllBytes($target))) -eq $expected)) {
            Write-BytesRetry $target ([System.IO.File]::ReadAllBytes($b.FullName))
            Write-Output "POZOR: obnoven soubor po prerusenem behu: $target"
            Remove-Item $b.FullName, $pathFile, $hashFile
        }
        else {
            Write-Output "POZOR: $target se od preruseneho behu zmenil - NEOBNOVUJI. Zkontroluj ho (git diff); zaloha: $($b.FullName)"
            Rename-Item $b.FullName ($b.Name + ".neobnoveno")
            Remove-Item $pathFile, $hashFile
        }
    }
}

$Filter = @($Filter | ForEach-Object { $_ -split "\|" } | ForEach-Object { $_.Trim() } | Where-Object { $_ -ne "" })
if ($Filter.Count -gt 0) {
    $mutations = @($mutations | Where-Object { $name = $_.Name; @($Filter | Where-Object { $name -like "*$_*" }).Count -gt 0 })
}

$partIndex, $partCount = @($Part -split "/" | ForEach-Object { [int]$_ })
if ($partIndex -gt $partCount) { Write-Output "FAIL: -Part $Part - poradi casti je vetsi nez jejich pocet"; exit 1 }
if ($partCount -gt 1) {
    $all = $mutations
    $mutations = @(for ($i = $partIndex - 1; $i -lt $all.Count; $i += $partCount) { $all[$i] })
}

if ($List) {
    $mutations | ForEach-Object { "{0,-66} {1}" -f $_.Name, $_.File }
    exit 0
}
if ($mutations.Count -eq 0) { Write-Output ("Zadna mutace neodpovida filtru '{0}'" -f ($Filter -join "', '")); exit 1 }

# Zmutovany text souboru, nebo $null, kdyz nektery vzor neni v textu presne jednou.
function Get-MutatedText([string]$text, $edits) {
    $crlf = $text.Contains("`r`n")
    $mutated = $text
    foreach ($e in $edits) {
        # zdrojaky maji CRLF nebo LF podle checkoutu - vzor se prizpusobi souboru
        $old = $e.Old -replace "`r`n", "`n"
        $new = $e.New -replace "`r`n", "`n"
        if ($crlf) { $old = $old -replace "`n", "`r`n"; $new = $new -replace "`n", "`r`n" }

        $first = $mutated.IndexOf($old, [System.StringComparison]::Ordinal)
        $second = -1
        if ($first -ge 0) { $second = $mutated.IndexOf($old, $first + 1, [System.StringComparison]::Ordinal) }
        if ($first -lt 0 -or $second -ge 0) { return $null }

        $mutated = $mutated.Substring(0, $first) + $new + $mutated.Substring($first + $old.Length)
    }
    return $mutated
}

# ---- -Check: jen platnost vzoru, bez prekladu a bez zmeny souboru ----
# Cte tak, aby nebranil zapisu: smi bezet vedle plneho behu (ten pak ale muze
# mit nektery soubor prave zmutovany a -Check ho ohlasi jako NEPLATNA).
if ($Check) {
    $invalid = 0
    foreach ($m in $mutations) {
        $text = $utf8.GetString((Read-BytesShared (Join-Path $repoRoot $m.File)))
        if ($null -eq (Get-MutatedText $text $m.Edits)) {
            Write-Output ("NEPLATNA    | {0} | vzor neni v souboru presne jednou - mutaci je treba opravit" -f $m.Name)
            $invalid++
        }
    }
    if ($invalid -eq 0) { Write-Output ("PASS: vsech {0} mutaci ma platne vzory" -f $mutations.Count); exit 0 }
    Write-Output ("FAIL: {0} z {1} mutaci ma neplatny vzor" -f $invalid, $mutations.Count)
    exit 1
}

if (-not (Test-Path $MSBuild)) { Write-Output "FAIL: MSBuild nenalezen: $MSBuild (predej -MSBuild)"; exit 1 }

New-Item -ItemType Directory -Force $backupDir | Out-Null

# Spusti proces s casovym limitem; vraci navratovy kod, $null pri prekroceni limitu.
function Invoke-WithTimeout([string]$file, [string]$arguments, [string]$outFile, [int]$seconds) {
    $startArgs = @{ FilePath = $file; WorkingDirectory = $repoRoot; NoNewWindow = $true
                    PassThru = $true; RedirectStandardOutput = $outFile }
    if ($arguments -ne "") { $startArgs.ArgumentList = $arguments }   # prazdny seznam Start-Process odmitne
    $p = Start-Process @startArgs
    $null = $p.Handle   # bez toho PowerShell 5.1 po skonceni procesu nezna ExitCode
    if (-not $p.WaitForExit($seconds * 1000)) {
        & taskkill /PID $p.Id /T /F 2>&1 | Out-Null
        $p.WaitForExit(10000) | Out-Null
        return $null
    }
    $p.WaitForExit()
    return $p.ExitCode
}

# 0 = prelozeno; cokoli jineho (i $null pri zaseku) = neprelozeno
function Invoke-Build {
    $sln = Join-Path $repoRoot "GLibpp.sln"
    $buildArgs = "`"$sln`" -t:GLibppTests -p:Configuration=$Config -p:Platform=x64 -p:GlibWarningsAsErrors=false -v:quiet -nologo"
    $code = Invoke-WithTimeout $MSBuild $buildArgs (Join-Path $backupDir "build.out") $BuildTimeoutSeconds
    if ($null -eq $code) { return -1 }
    return $code
}

# Vraci objekt { Finished, Fails, Summary }. Zamerne ne hole pole: PowerShell
# prazdne pole pri navratu z funkce zmeni na $null a jednoprvkove na retezec,
# takze by "zadna kontrola neselhala" neslo odlisit od "testy nedobehly".
function Invoke-Tests {
    $outFile = Join-Path $backupDir "tests.out"
    $code = Invoke-WithTimeout $exe "" $outFile $TimeoutSeconds
    if ($null -eq $code) { return @{ Finished = $false; Fails = @(); Summary = "" } }

    $lines = @(Get-Content $outFile)
    $fails = @($lines | Where-Object { $_ -like "[[]FAIL]*" })
    # radek "N kontrol, M selhalo" dokazuje, ze runner dobehl az na konec
    $summary = @($lines | Where-Object { $_ -match "^\d+ kontrol, \d+ selhalo" })
    $text = ""; if ($summary.Count -gt 0) { $text = $summary[0] }
    return @{ Finished = ($summary.Count -gt 0); Fails = $fails; Summary = $text }
}

# ---- vychozi stav: bez prochazejicich testu mutace nic nedokazuji ----
if ((Invoke-Build) -ne 0) { Write-Output "FAIL: puvodni kod se nepodarilo prelozit - mutace nema smysl poustet"; exit 1 }
$baseline = Invoke-Tests
if (-not $baseline.Finished -or $baseline.Fails.Count -gt 0) {
    Write-Output "FAIL: testy neprochazeji uz na puvodnim kodu - kazda mutace by vypadala jako zachycena"
    exit 1
}
Write-Output ("vychozi stav: " + $baseline.Summary)

$caughtAll = $true
$index = 0

foreach ($m in $mutations) {
    $index++
    $path = Join-Path $repoRoot $m.File
    $original = [System.IO.File]::ReadAllBytes($path)
    $text = $utf8.GetString($original)

    # vsechny upravy mutace nad textem; kazdy vzor musi sedet presne jednou
    $mutated = Get-MutatedText $text $m.Edits
    if ($null -eq $mutated) {
        Write-Output ("NEPLATNA    | {0} | vzor neni v souboru presne jednou - mutaci je treba opravit" -f $m.Name)
        $caughtAll = $false
        continue
    }

    $mutatedBytes = $utf8.GetBytes($mutated)

    # zaloha: cesta a otisk mutace se zapisuji PRED zalohou samotnou, aby
    # zotaveni nikdy nenaslo zalohu bez udaju, kam a za jakych podminek patri
    $backup = Join-Path $backupDir ("{0}.zaloha" -f $index)
    [System.IO.File]::WriteAllText($backup + ".cesta", $path)
    [System.IO.File]::WriteAllText($backup + ".mutovano", (Get-Hash $mutatedBytes))
    [System.IO.File]::WriteAllBytes($backup, $original)

    try {
        Write-BytesRetry $path $mutatedBytes

        if ((Invoke-Build) -ne 0) {
            # mutace, ktera se neprelozi, nic nedokazuje - je treba ji prepsat
            Write-Output ("NEPRELOZENA | {0}" -f $m.Name)
            $caughtAll = $false
        }
        else {
            $result = Invoke-Tests
            if (-not $result.Finished) {
                Write-Output ("ZACHYCENO   | {0} | testy nedobehly (zasek nebo pad)" -f $m.Name)
            }
            elseif ($result.Fails.Count -gt 0) {
                Write-Output ("ZACHYCENO   | {0} | selhalo kontrol: {1}" -f $m.Name, $result.Fails.Count)
                Write-Output ("              " + $result.Fails[0])
            }
            else {
                Write-Output ("NEZACHYCENO | {0} | zadna kontrola neselhala - dira v testech" -f $m.Name)
                $caughtAll = $false
            }
        }
    }
    finally {
        Write-BytesRetry $path $original
        Remove-Item $backup, ($backup + ".cesta"), ($backup + ".mutovano") -ErrorAction SilentlyContinue
    }
}

# puvodni kod musi po vsem zase prochazet
$cleanBuild = Invoke-Build
$clean = Invoke-Tests
$cleanOk = ($cleanBuild -eq 0) -and $clean.Finished -and ($clean.Fails.Count -eq 0)

Write-Output "---"
if ($cleanOk) { Write-Output ("puvodni kod: build OK, testy prochazeji (" + $clean.Summary + ")") }
else { Write-Output ("FAIL: puvodni kod po vraceni neprochazi (build {0}, dobehlo {1}, selhalo {2})" -f $cleanBuild, $clean.Finished, $clean.Fails.Count) }

if ($caughtAll -and $cleanOk) {
    Write-Output ("PASS: vsech {0} mutaci zachyceno" -f $mutations.Count)
    exit 0
}
Write-Output "FAIL: nektera mutace prosla nebo je neplatna - viz vyse"
exit 1
