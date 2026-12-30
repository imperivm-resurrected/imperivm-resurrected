// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "app/worldgpu.h"

#include "app/shaders.h"
#include "app/worldlabels.h"
#include "core/addrbudget.h"
#include "core/log.h"
#include "core/sysinfo.h"
#include "game/routedots.h"
#include "game/worldcam.h"
#include "game/worldfog.h"
#include "game/worldobjects.h"
#include "game/worldsprites.h"
#include "game/worldterrain.h"
#include "game/worldwater.h"
#include "game/worldzoom.h"
#include "hooks/displaymode.h"

namespace {
// A dot without an arrow has this angle or more (shaders/dot.hlsl).
const float kNoLook = 100;

struct RouteInstance {
	float ends[4];
	uint32_t rgba;
};
struct QuadConstants {
	float dst[4], src[4], info[4], opts[4], fill[4], water[4], map[4], flow[4];
};
struct SpriteConstants {
	float cam[4], ndc[4], look[4], army[4];
};
struct SeenConstants {
	float grid[4], size[4];
};
struct FogConstants {
	float cam[4], grid[4], opts[4], dst[4];
};
struct OwnedConstants {
	float cam[4], grid[4], opts[4], more[4], soft[4];
};

template <class T> void SafeRelease(T *&p)
{
	if (p) {
		p->Release();
		p = nullptr;
	}
}

struct Resources {
	bool tried = false, ok = false;
	ID3D11Device *dev = nullptr;
	ID3D11VertexShader *quadVs = nullptr, *stripVs = nullptr, *spriteVs = nullptr, *seenVs = nullptr, *fogVs = nullptr, *routeVs = nullptr, *dotVs = nullptr, *zoneVs = nullptr, *armyVs = nullptr, *closeVs = nullptr, *foamVs = nullptr;
	ID3D11PixelShader *quadPs = nullptr, *stripPs = nullptr, *spritePs = nullptr, *seenPs = nullptr, *fogPs = nullptr, *routePs = nullptr, *dotPs = nullptr, *zonePs = nullptr, *armyPs = nullptr, *closePs = nullptr, *foamPs = nullptr;
	ID3D11InputLayout *stripLayout = nullptr, *spriteLayout = nullptr, *seenLayout = nullptr, *routeLayout = nullptr, *zoneLayout = nullptr, *foamLayout = nullptr;
	ID3D11Buffer *quadCb = nullptr, *spriteCb = nullptr, *seenCb = nullptr, *fogCb = nullptr, *ownedCb = nullptr;
	ID3D11RasterizerState *scissor = nullptr;
	ID3D11BlendState *premultiplied = nullptr, *brightest = nullptr, *multiply = nullptr;
	ID3D11SamplerState *linear = nullptr, *point = nullptr, *tiled = nullptr, *tiledPoint = nullptr;
	// The far land (game/worldterrain.h): one texture with every mip level, made again from its strips with GenerateMips.
	DXGI_FORMAT landFormat = DXGI_FORMAT_UNKNOWN;
	int landMaxSide = 0, landTexelBytes = 0;
	size_t landBudget = 0;
	ID3D11Texture2D *land = nullptr;
	ID3D11ShaderResourceView *landSrv = nullptr;
	WorldTerrainLayout landLayout;
	int landStrips = 0;
	bool landDirty = false, landWhole = false;
	int64_t landMipsAt = 0;
	// What is seen of the land where its strips are still to come.
	ID3D11ShaderResourceView *sketchSrv = nullptr;
	// What moves of it (game/worldwater.h), null while the water is still: the pictures of the waters and the foam, the game's masks, how much
	// water the far land and the strips near the camera show, and the squares with foam.
	std::shared_ptr<const WorldWater> water;
	bool waterTried = false, waterDirty = false;
	ID3D11ShaderResourceView *shallowSrv = nullptr, *deepSrv = nullptr, *foamSrv = nullptr, *maskSrv = nullptr, *farWaterSrv = nullptr, *nearWaterSrv = nullptr;
	ID3D11Texture2D *farWater = nullptr, *nearWater = nullptr;
	ID3D11Buffer *shores = nullptr;
	UINT shoreCount = 0;
	std::vector<WorldTerrainTile> landTaken;
	std::vector<uint32_t> landBgra;
	// The land near the camera: an array of its strips at 1:1.
	ID3D11Texture2D *nearLand = nullptr;
	ID3D11ShaderResourceView *nearSrv = nullptr;
	bool nearTried = false;
	std::vector<WorldNearPiece> nearTaken;
	ID3D11Buffer *landInstances = nullptr;
	UINT landRoom = 0, landCount = 0;
	// The objects: the atlas of their pictures, an array at a time as they come, their palettes, whose they are (WorldSpritesEpoch), and
	// the instances.
	ID3D11Texture2D *atlas[kWorldAtlasArrays] = {}, *palettes = nullptr;
	ID3D11ShaderResourceView *atlasSrv[kWorldAtlasArrays] = {}, *palettesSrv = nullptr;
	int atlasRoom = 0;
	bool atlasFailed = false;
	uint64_t epoch = 0;
	WorldSpriteUploads uploads;
	ID3D11Buffer *sprites = nullptr, *viewers = nullptr;
	// What goes over the fog: the supply routes and the selection box's four sides.
	ID3D11Buffer *marks = nullptr, *routes = nullptr, *dots = nullptr;
	UINT markRoom = 0, markCount = 0, routeRoom = 0, routeCount = 0, dotRoom = 0, dotCount = 0;
	// Whose things are: the settlements, and the soldiers with the texture of their shapes, as large as the back buffer.
	ID3D11Buffer *zones = nullptr, *armies = nullptr;
	UINT zoneRoom = 0, zoneCount = 0, armyRoom = 0, armyCount = 0;
	ID3D11ShaderResourceView *shapesSrv = nullptr, *outlineSrv = nullptr;
	ID3D11RenderTargetView *shapesRtv = nullptr, *outlineRtv = nullptr;
	// The buildings' at half the size: grown, and shrunk again.
	ID3D11ShaderResourceView *closedSrv[2] = {};
	ID3D11RenderTargetView *closedRtv[2] = {};
	ID3D11Buffer *outlines = nullptr;
	UINT outlineRoom = 0, outlineCount = 0;
	int shapesW = 0, shapesH = 0;
	// The respawn timers' letters: the texts they are of, their height and where each is in their picture.
	ID3D11ShaderResourceView *labelsSrv = nullptr;
	// The settlements on the minimap, what they were made of and their size.
	ID3D11ShaderResourceView *placesSrv = nullptr;
	std::vector<WorldDot> places;
	std::vector<SupplyRoute> placesRoutes;
	int placesW = 0, placesH = 0;
	// Its heroes' mark, one for each colour, at this many pixels for one of the design size.
	std::vector<std::pair<uint32_t, ID3D11ShaderResourceView *>> heroMarks;
	float heroUnit = 0;
	std::vector<std::string> labelTexts;
	int labelsPx = 0;
	WorldLabels labels;
	UINT spriteRoom = 0, viewerRoom = 0, spriteCount = 0, viewerCount = 0;
	uint64_t sceneSerial = 0, frameSerial = 0;
	// The fog: the explored grid and what is seen now, in its cells.
	ID3D11Texture2D *explored = nullptr, *seen = nullptr;
	ID3D11ShaderResourceView *exploredSrv = nullptr, *seenSrv = nullptr;
	ID3D11RenderTargetView *seenRtv = nullptr;
	uint64_t exploredId = 0;
	int fogCols = 0, fogRows = 0;
	float fogX0 = 0, fogY0 = 0, fogCell = 1;
	// The match the textures above are of (game/worldzoom.h's WorldZoomMatchSerial).
	uint64_t match = 0;
};
Resources g;

// The far land's mip levels are made again at most this often while its strips come, and once when the last strip is in.
const double kLandMipsEverySeconds = 1.0;
// A buffer of instances is made again smaller when it holds this many and four times what it is given.
const UINT kInstancesKeep = 65536;
// What the far land's texture may take of the card's memory, its mips included.
const size_t kLandBudgetLeast = static_cast<size_t>(171) << 20, kLandBudgetMost = static_cast<size_t>(512) << 20;
// Strips taken from game/worldterrain.h with each frame.
const size_t kLandStripsAFrame = 256;
// Pictures of the objects put on the card with each frame, in bytes; an array of the atlas takes this much.
const size_t kPicturesAFrame = static_cast<size_t>(12) << 20;
const size_t kAtlasArrayBytes = static_cast<size_t>(kWorldAtlasSide) * kWorldAtlasSide * kWorldAtlasArrayPages;
// What is out of sight is this dark.
const float kOutOfSight = 0.5f;

struct Timing {
	int64_t freq = 0, since = 0, total = 0, worst = 0;
	int passes = 0;
	int64_t instances = 0, blobs = 0, blobBytes = 0, strips = 0;
};
Timing g_timing;

void ReleaseWater()
{
	SafeRelease(g.shores);
	SafeRelease(g.nearWaterSrv);
	SafeRelease(g.nearWater);
	SafeRelease(g.farWaterSrv);
	SafeRelease(g.farWater);
	SafeRelease(g.maskSrv);
	SafeRelease(g.foamSrv);
	SafeRelease(g.deepSrv);
	SafeRelease(g.shallowSrv);
	g.water.reset();
	g.waterDirty = false;
	g.shoreCount = 0;
}

void ReleaseLand()
{
	ReleaseWater();
	SafeRelease(g.sketchSrv);
	SafeRelease(g.landSrv);
	SafeRelease(g.land);
	g.landLayout = WorldTerrainLayout();
	g.landStrips = 0;
	g.landDirty = g.landWhole = false;
}

void ReleaseFog()
{
	SafeRelease(g.seenRtv);
	SafeRelease(g.seenSrv);
	SafeRelease(g.seen);
	SafeRelease(g.exploredSrv);
	SafeRelease(g.explored);
	g.exploredId = 0;
	g.fogCols = g.fogRows = 0;
}

void ReleaseShapes()
{
	SafeRelease(g.shapesRtv);
	SafeRelease(g.shapesSrv);
	SafeRelease(g.outlineRtv);
	SafeRelease(g.outlineSrv);
	for (int i = 0; i < 2; i++) {
		SafeRelease(g.closedRtv[i]);
		SafeRelease(g.closedSrv[i]);
	}
	g.shapesW = g.shapesH = 0;
}

void ReleaseAtlas()
{
	for (int i = 0; i < kWorldAtlasArrays; i++) {
		SafeRelease(g.atlasSrv[i]);
		SafeRelease(g.atlas[i]);
	}
	SafeRelease(g.palettesSrv);
	SafeRelease(g.palettes);
}

void ReleaseHeroMarks()
{
	for (auto &mark : g.heroMarks) SafeRelease(mark.second);
	g.heroMarks.clear();
}

// What is kept of a match: its strips near the camera, the instances and the fog. The far land goes with its layout (WorldGpuPump), the
// pictures of its objects with theirs (PumpPictures).
void ReleaseMatch()
{
	ReleaseFog();
	ReleaseShapes();
	SafeRelease(g.zones);
	SafeRelease(g.armies);
	SafeRelease(g.outlines);
	g.outlineRoom = g.outlineCount = 0;
	g.zoneRoom = g.zoneCount = g.armyRoom = g.armyCount = 0;
	SafeRelease(g.nearSrv);
	SafeRelease(g.nearLand);
	g.nearTried = false;
	SafeRelease(g.viewers);
	SafeRelease(g.marks);
	SafeRelease(g.routes);
	SafeRelease(g.dots);
	SafeRelease(g.labelsSrv);
	g.labelTexts.clear();
	SafeRelease(g.placesSrv);
	g.places.clear();
	g.placesRoutes.clear();
	g.placesW = g.placesH = 0;
	ReleaseHeroMarks();
	g.labelsPx = 0;
	g.markRoom = g.markCount = g.routeRoom = g.routeCount = g.dotRoom = g.dotCount = 0;
	SafeRelease(g.sprites);
	SafeRelease(g.landInstances);
	g.spriteRoom = g.viewerRoom = g.spriteCount = g.viewerCount = g.landRoom = g.landCount = 0;
	g.sceneSerial = g.frameSerial = 0;
	g.nearTaken = std::vector<WorldNearPiece>();
	g.landTaken = std::vector<WorldTerrainTile>();
	g.landBgra = std::vector<uint32_t>();
}

void ReleaseAll()
{
	ReleaseMatch();
	ReleaseAtlas();
	ReleaseLand();
	SafeRelease(g.tiledPoint);
	SafeRelease(g.tiled);
	SafeRelease(g.point);
	SafeRelease(g.linear);
	SafeRelease(g.multiply);
	SafeRelease(g.brightest);
	SafeRelease(g.premultiplied);
	SafeRelease(g.scissor);
	SafeRelease(g.ownedCb);
	SafeRelease(g.fogCb);
	SafeRelease(g.seenCb);
	SafeRelease(g.spriteCb);
	SafeRelease(g.quadCb);
	SafeRelease(g.foamLayout);
	SafeRelease(g.zoneLayout);
	SafeRelease(g.routeLayout);
	SafeRelease(g.seenLayout);
	SafeRelease(g.spriteLayout);
	SafeRelease(g.stripLayout);
	SafeRelease(g.foamPs);
	SafeRelease(g.armyPs);
	SafeRelease(g.closePs);
	SafeRelease(g.zonePs);
	SafeRelease(g.dotPs);
	SafeRelease(g.routePs);
	SafeRelease(g.fogPs);
	SafeRelease(g.seenPs);
	SafeRelease(g.spritePs);
	SafeRelease(g.stripPs);
	SafeRelease(g.quadPs);
	SafeRelease(g.foamVs);
	SafeRelease(g.armyVs);
	SafeRelease(g.closeVs);
	SafeRelease(g.zoneVs);
	SafeRelease(g.dotVs);
	SafeRelease(g.routeVs);
	SafeRelease(g.fogVs);
	SafeRelease(g.seenVs);
	SafeRelease(g.spriteVs);
	SafeRelease(g.stripVs);
	SafeRelease(g.quadVs);
}

bool MakeConstants(ID3D11Device *dev, UINT bytes, ID3D11Buffer *&cb)
{
	D3D11_BUFFER_DESC cbd = {};
	cbd.Usage = D3D11_USAGE_DYNAMIC;
	cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	cbd.ByteWidth = bytes;
	return SUCCEEDED(dev->CreateBuffer(&cbd, nullptr, &cb));
}

bool Create(ID3D11Device *dev)
{
	const struct {
		Shader shader;
		ID3D11VertexShader **vs;
		ID3D11PixelShader **ps;
	} shaders[] = {
		{Shader::kQuad, &g.quadVs, &g.quadPs},
		{Shader::kStrip, &g.stripVs, &g.stripPs},
		{Shader::kSprite, &g.spriteVs, &g.spritePs},
		{Shader::kSeen, &g.seenVs, &g.seenPs},
		{Shader::kFog, &g.fogVs, &g.fogPs},
		{Shader::kRoute, &g.routeVs, &g.routePs},
		{Shader::kDot, &g.dotVs, &g.dotPs},
		{Shader::kZone, &g.zoneVs, &g.zonePs},
		{Shader::kArmy, &g.armyVs, &g.armyPs},
		{Shader::kClose, &g.closeVs, &g.closePs},
		{Shader::kFoam, &g.foamVs, &g.foamPs},
	};
	bool ok = true;
	for (const auto &s : shaders) {
		const ShaderCode vs = VertexShader(s.shader), ps = PixelShader(s.shader);
		ok = ok && SUCCEEDED(dev->CreateVertexShader(vs.data, vs.size, nullptr, s.vs)) && SUCCEEDED(dev->CreatePixelShader(ps.data, ps.size, nullptr, s.ps));
	}
	const auto layout = [&](const D3D11_INPUT_ELEMENT_DESC *parts, UINT count, Shader shader, ID3D11InputLayout **out) {
		const ShaderCode vs = VertexShader(shader);
		ok = ok && SUCCEEDED(dev->CreateInputLayout(parts, count, vs.data, vs.size, out));
	};
	// One instance a picture: WorldSprite, WorldLandStrip and WorldViewer of game/worldobjects.h.
	const D3D11_INPUT_ELEMENT_DESC sprite[] = {
		{"RECT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"CELL", 0, DXGI_FORMAT_R16G16B16A16_UINT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"LOOK", 0, DXGI_FORMAT_R8G8B8A8_UINT, 0, 24, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 28, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"ALPHA", 0, DXGI_FORMAT_R32_FLOAT, 0, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"BACK", 0, DXGI_FORMAT_R16G16_SINT, 0, 36, D3D11_INPUT_PER_INSTANCE_DATA, 1},
	};
	const D3D11_INPUT_ELEMENT_DESC strip[] = {
		{"RECT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"SLOT", 0, DXGI_FORMAT_R32_FLOAT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"SHOWN", 0, DXGI_FORMAT_R32_FLOAT, 0, 20, D3D11_INPUT_PER_INSTANCE_DATA, 1},
	};
	const D3D11_INPUT_ELEMENT_DESC foam[] = {
		{"AT", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"OF", 0, DXGI_FORMAT_R8G8B8A8_UINT, 0, 8, D3D11_INPUT_PER_INSTANCE_DATA, 1},
	};
	layout(foam, 2, Shader::kFoam, &g.foamLayout);
	const D3D11_INPUT_ELEMENT_DESC viewer[] = {{"VIEWER", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1}};
	const D3D11_INPUT_ELEMENT_DESC route[] = {
		{"ENDS", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
	};
	// WorldZone of game/worldobjects.h: its corners two by two.
	static_assert(kZoneCorners == 16 && sizeof(WorldZone) == 140, "the presenter reads a zone as this");
	D3D11_INPUT_ELEMENT_DESC zone[11] = {};
	for (UINT i = 0; i < 8; i++) zone[i] = {"CORNERS", i, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16 * i, D3D11_INPUT_PER_INSTANCE_DATA, 1};
	zone[8] = {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 128, D3D11_INPUT_PER_INSTANCE_DATA, 1};
	zone[9] = {"COUNT", 0, DXGI_FORMAT_R32_UINT, 0, 132, D3D11_INPUT_PER_INSTANCE_DATA, 1};
	zone[10] = {"GROW", 0, DXGI_FORMAT_R32_FLOAT, 0, 136, D3D11_INPUT_PER_INSTANCE_DATA, 1};
	layout(zone, 11, Shader::kZone, &g.zoneLayout);
	layout(route, 2, Shader::kRoute, &g.routeLayout);
	layout(sprite, 6, Shader::kSprite, &g.spriteLayout);
	layout(strip, 3, Shader::kStrip, &g.stripLayout);
	layout(viewer, 1, Shader::kSeen, &g.seenLayout);
	ok = ok && MakeConstants(dev, sizeof(QuadConstants), g.quadCb) && MakeConstants(dev, sizeof(SpriteConstants), g.spriteCb) &&
		MakeConstants(dev, sizeof(SeenConstants), g.seenCb) && MakeConstants(dev, sizeof(FogConstants), g.fogCb) &&
		MakeConstants(dev, sizeof(OwnedConstants), g.ownedCb);

	D3D11_RASTERIZER_DESC rd = {};
	rd.FillMode = D3D11_FILL_SOLID;
	rd.CullMode = D3D11_CULL_NONE;
	rd.DepthClipEnable = TRUE;
	rd.ScissorEnable = TRUE;
	ok = ok && SUCCEEDED(dev->CreateRasterizerState(&rd, &g.scissor));

	D3D11_BLEND_DESC bd = {};
	D3D11_RENDER_TARGET_BLEND_DESC &rt = bd.RenderTarget[0];
	rt.BlendEnable = TRUE;
	rt.SrcBlend = D3D11_BLEND_ONE;
	rt.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
	rt.BlendOp = D3D11_BLEND_OP_ADD;
	rt.SrcBlendAlpha = D3D11_BLEND_ONE;
	rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
	rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	ok = ok && SUCCEEDED(dev->CreateBlendState(&bd, &g.premultiplied));
	rt.SrcBlend = rt.DestBlend = rt.SrcBlendAlpha = rt.DestBlendAlpha = D3D11_BLEND_ONE;
	rt.BlendOp = rt.BlendOpAlpha = D3D11_BLEND_OP_MAX;
	ok = ok && SUCCEEDED(dev->CreateBlendState(&bd, &g.brightest));
	rt.SrcBlend = D3D11_BLEND_ZERO;
	rt.DestBlend = D3D11_BLEND_SRC_COLOR;
	rt.SrcBlendAlpha = D3D11_BLEND_ZERO;
	rt.DestBlendAlpha = D3D11_BLEND_ONE;
	rt.BlendOp = rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	ok = ok && SUCCEEDED(dev->CreateBlendState(&bd, &g.multiply));

	D3D11_SAMPLER_DESC smp = {};
	smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	smp.MaxLOD = D3D11_FLOAT32_MAX;
	ok = ok && SUCCEEDED(dev->CreateSamplerState(&smp, &g.linear));
	// Past one back-buffer pixel a texel, each texel a block: the minification still takes the mip levels.
	smp.Filter = D3D11_FILTER_MIN_LINEAR_MAG_MIP_POINT;
	ok = ok && SUCCEEDED(dev->CreateSamplerState(&smp, &g.point));
	smp.AddressU = smp.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
	ok = ok && SUCCEEDED(dev->CreateSamplerState(&smp, &g.tiledPoint));
	smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	ok = ok && SUCCEEDED(dev->CreateSamplerState(&smp, &g.tiled));
	if (!ok) ReleaseAll();
	return ok;
}

// The card's own memory, and the system's it may use.
struct CardMemory {
	uint64_t own = 0, shared = 0;
};

CardMemory MemoryOf(ID3D11Device *dev)
{
	CardMemory m;
	IDXGIDevice *dxgi = nullptr;
	IDXGIAdapter *adapter = nullptr;
	if (SUCCEEDED(dev->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void **>(&dxgi))) && SUCCEEDED(dxgi->GetAdapter(&adapter))) {
		DXGI_ADAPTER_DESC d = {};
		if (SUCCEEDED(adapter->GetDesc(&d))) m = {d.DedicatedVideoMemory, d.SharedSystemMemory};
	}
	SafeRelease(adapter);
	SafeRelease(dxgi);
	return m;
}

// What the far land's texture may take: a sixth of the card's own memory, of which this process of 32 bits is told 3 GB at most. From there
// on the largest maps are kept at 1:2, as sharp as the game's own land up to z 0.5.
size_t LandBudget(const CardMemory &m)
{
	return static_cast<size_t>(std::clamp<uint64_t>(m.own / 6, kLandBudgetLeast, kLandBudgetMost));
}

// How many pages of pictures the card is asked to hold: a quarter of its memory (of the half of the system's it may use, when it has
// little of its own), in whole arrays.
int PicturesRoom(const CardMemory &m)
{
	const uint64_t bytes = std::max(m.own, m.shared / 2);
	return static_cast<int>(std::clamp<uint64_t>(bytes / 4 / kAtlasArrayBytes, 1, kWorldAtlasArrays)) * kWorldAtlasArrayPages;
}

bool Ready(ID3D11Device *dev)
{
	if (g.tried) return g.ok && g.dev == dev;
	g.tried = true;
	g.dev = dev;
	g.ok = Create(dev);
	if (g.ok) {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		g_timing.freq = f.QuadPart > 0 ? f.QuadPart : 1;
		// The land is kept in the game's own 16-bit format when the card can sample it and make its mips, else in 32 bits.
		const UINT need = D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE | D3D11_FORMAT_SUPPORT_RENDER_TARGET | D3D11_FORMAT_SUPPORT_MIP |
			D3D11_FORMAT_SUPPORT_MIP_AUTOGEN;
		int bytes = 0;
		UINT support = 0;
		if (SUCCEEDED(dev->CheckFormatSupport(DXGI_FORMAT_B5G5R5A1_UNORM, &support)) && (support & need) == need) {
			g.landFormat = DXGI_FORMAT_B5G5R5A1_UNORM;
			bytes = 2;
		}
		else if (SUCCEEDED(dev->CheckFormatSupport(DXGI_FORMAT_B8G8R8A8_UNORM, &support)) && (support & need) == need) {
			g.landFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
			bytes = 4;
		}
		const int maxSide = dev->GetFeatureLevel() >= D3D_FEATURE_LEVEL_11_0 ? D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION : 8192;
		const CardMemory memory = MemoryOf(dev);
		g.landMaxSide = bytes ? maxSide : 0;
		g.landTexelBytes = bytes;
		g.landBudget = LandBudget(memory);
		WorldTerrainSetPresenter(g.landMaxSide, g.landTexelBytes, g.landBudget);
		g.atlasRoom = PicturesRoom(memory);
		WorldSpritesSetRoom(g.atlasRoom);
		LogI("render", "world: ready (land in %d-bit texels, up to %d a side and %zu MB; up to %d pages of %d x %d for the objects)", bytes * 8, maxSide,
			g.landBudget >> 20, g.atlasRoom, kWorldAtlasSide, kWorldAtlasSide);
		if (!bytes) LogW("render", "world: the card cannot keep the land with its mips; the land is not drawn");
	}
	else {
		LogE("render", "world: its shaders or states could not be made; the continuous zoom stays off");
		WorldCamSetPresenterReady(false);
	}
	return g.ok;
}

// An R8 texture of w x h for the shaders, empty.
bool MakeTexture(int w, int h, DXGI_FORMAT format, ID3D11Texture2D *&tex, ID3D11ShaderResourceView *&srv)
{
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = w;
	td.Height = h;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = format;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	if (FAILED(g.dev->CreateTexture2D(&td, nullptr, &tex)) || FAILED(g.dev->CreateShaderResourceView(tex, nullptr, &srv))) {
		SafeRelease(tex);
		return false;
	}
	return true;
}

// A texture for the layout with every mip level, transparent.
bool MakeLand(ID3D11DeviceContext *ctx, const WorldTerrainLayout &layout)
{
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = layout.w;
	td.Height = layout.h;
	td.MipLevels = 0;
	td.ArraySize = 1;
	td.Format = g.landFormat;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
	td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
	ID3D11RenderTargetView *rtv = nullptr;
	const bool ok = SUCCEEDED(g.dev->CreateTexture2D(&td, nullptr, &g.land)) && SUCCEEDED(g.dev->CreateShaderResourceView(g.land, nullptr, &g.landSrv)) &&
		SUCCEEDED(g.dev->CreateRenderTargetView(g.land, nullptr, &rtv));
	if (!ok) {
		SafeRelease(g.landSrv);
		SafeRelease(g.land);
		return false;
	}
	const float clear[4] = {0, 0, 0, 0};
	ctx->ClearRenderTargetView(rtv, clear);
	SafeRelease(rtv);
	ctx->GenerateMips(g.landSrv);
	return true;
}

// An array of pictures one under another, each with its mip levels.
bool MakePictures(ID3D11DeviceContext *ctx, int w, int h, int count, DXGI_FORMAT format, const void *texels, UINT pitch, ID3D11ShaderResourceView *&srv)
{
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = static_cast<UINT>(w);
	td.Height = static_cast<UINT>(h);
	td.ArraySize = static_cast<UINT>(count);
	td.Format = format;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
	td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
	ID3D11Texture2D *texture = nullptr;
	if (FAILED(g.dev->CreateTexture2D(&td, nullptr, &texture))) return false;
	texture->GetDesc(&td);
	D3D11_SHADER_RESOURCE_VIEW_DESC sd = {};
	sd.Format = format;
	sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
	sd.Texture2DArray.MipLevels = td.MipLevels;
	sd.Texture2DArray.ArraySize = td.ArraySize;
	const bool ok = SUCCEEDED(g.dev->CreateShaderResourceView(texture, &sd, &srv));
	for (int i = 0; ok && i < count; i++) {
		ctx->UpdateSubresource(texture, D3D11CalcSubresource(0, static_cast<UINT>(i), td.MipLevels), nullptr,
			static_cast<const uint8_t *>(texels) + static_cast<size_t>(pitch) * h * i, pitch, 0);
	}
	if (ok) ctx->GenerateMips(srv);
	SafeRelease(texture);
	return ok;
}

const void *LandTexels(const std::vector<uint16_t> &texels, UINT &pitchBytes, int w);

bool MakePattern(ID3D11DeviceContext *ctx, const WorldWaterPattern &p, ID3D11ShaderResourceView *&srv)
{
	UINT pitch = 0;
	const void *texels = LandTexels(p.texels, pitch, p.w);
	return MakePictures(ctx, p.w, p.h, p.frames, g.landFormat, texels, pitch, srv);
}

// The sketch of the land, on the card. Without it the land not drawn yet is black.
void MakeSketchPicture(const LandSketch &s)
{
	SafeRelease(g.sketchSrv);
	UINT pitch = 0;
	D3D11_SUBRESOURCE_DATA data = {};
	data.pSysMem = LandTexels(s.texels, pitch, s.w);
	data.SysMemPitch = pitch;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = static_cast<UINT>(s.w);
	td.Height = static_cast<UINT>(s.h);
	td.MipLevels = td.ArraySize = td.SampleDesc.Count = 1;
	td.Format = g.landFormat;
	td.Usage = D3D11_USAGE_IMMUTABLE;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	ID3D11Texture2D *texture = nullptr;
	const bool ok = SUCCEEDED(g.dev->CreateTexture2D(&td, &data, &texture)) && SUCCEEDED(g.dev->CreateShaderResourceView(texture, nullptr, &g.sketchSrv));
	SafeRelease(texture);
	if (ok) LogD("render", "world: a sketch of the land, %d x %d at 1:%d", s.w, s.h, s.scale);
	else LogW("render", "world: no sketch of the land (%d x %d)", s.w, s.h);
}

// What moves of the land, on the card. Without it the water stays still.
void MakeWater(ID3D11DeviceContext *ctx, const std::shared_ptr<const WorldWater> &water)
{
	ReleaseWater();
	if (!water) return;
	const WorldWater &w = *water;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = static_cast<UINT>(w.w);
	td.Height = static_cast<UINT>(w.h);
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_R8G8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
	td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
	ID3D11RenderTargetView *rtv = nullptr;
	bool ok = MakePattern(ctx, w.shallow, g.shallowSrv) && MakePattern(ctx, w.deep, g.deepSrv) &&
		SUCCEEDED(g.dev->CreateTexture2D(&td, nullptr, &g.farWater)) && SUCCEEDED(g.dev->CreateShaderResourceView(g.farWater, nullptr, &g.farWaterSrv)) &&
		SUCCEEDED(g.dev->CreateRenderTargetView(g.farWater, nullptr, &rtv));
	if (ok) {
		const float clear[4] = {0, 0, 0, 0};
		ctx->ClearRenderTargetView(rtv, clear);
		ctx->GenerateMips(g.farWaterSrv);
	}
	SafeRelease(rtv);
	td.Width = kWorldNearW / kWaterNearScale;
	td.Height = kWorldNearH / kWaterNearScale;
	td.MipLevels = 1;
	td.ArraySize = kWorldNearSlots;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	td.MiscFlags = 0;
	ok = ok && SUCCEEDED(g.dev->CreateTexture2D(&td, nullptr, &g.nearWater)) && SUCCEEDED(g.dev->CreateShaderResourceView(g.nearWater, nullptr, &g.nearWaterSrv));
	if (ok && !w.shores.empty()) {
		D3D11_BUFFER_DESC bd = {};
		bd.Usage = D3D11_USAGE_IMMUTABLE;
		bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
		bd.ByteWidth = static_cast<UINT>(w.shores.size() * sizeof(WorldFoam));
		const D3D11_SUBRESOURCE_DATA data = {w.shores.data(), 0, 0};
		ok = MakePattern(ctx, w.foam, g.foamSrv) && MakePictures(ctx, kWaterMaskW, kWaterMaskH, kWaterMasks, DXGI_FORMAT_R8_UNORM, w.masks.data(), kWaterMaskW, g.maskSrv) &&
			SUCCEEDED(g.dev->CreateBuffer(&bd, &data, &g.shores));
		if (ok) g.shoreCount = static_cast<UINT>(w.shores.size());
	}
	if (!ok) {
		ReleaseWater();
		LogE("render", "world: the textures of the water could not be made; it stays still");
		return;
	}
	g.water = water;
	LogD("render", "world: the water is on the card: how much shows of it in %d x %d texels, %u squares with foam", w.w, w.h, g.shoreCount);
}

// The card has no memory for that texture: the land is drawn again for one of half its budget, while that leaves a texture to speak of.
void NoLand(const WorldTerrainLayout &layout)
{
	LogE("render", "world: the land's texture (%d x %d) could not be made with %zu MB", layout.w, layout.h, g.landBudget >> 20);
	if (g.landBudget < static_cast<size_t>(16) << 20) return;
	g.landBudget /= 2;
	WorldTerrainSetPresenter(g.landMaxSide, g.landTexelBytes, g.landBudget);
}

// 555 texels with the top bit for land, as the land's texture keeps them.
const void *LandTexels(const std::vector<uint16_t> &texels, UINT &pitchBytes, int w)
{
	if (g.landFormat == DXGI_FORMAT_B5G5R5A1_UNORM) {
		pitchBytes = static_cast<UINT>(w * 2);
		return texels.data();
	}
	g.landBgra.resize(texels.size());
	const auto five = [](unsigned v) { return (v * 255 + 15) / 31; };
	for (size_t i = 0; i < texels.size(); i++) {
		const unsigned p = texels[i];
		g.landBgra[i] = p & 0x8000 ? 0xff000000u | (five((p >> 10) & 31) << 16) | (five((p >> 5) & 31) << 8) | five(p & 31) : 0;
	}
	pitchBytes = static_cast<UINT>(w * 4);
	return g.landBgra.data();
}

void UploadStrip(ID3D11DeviceContext *ctx, const WorldTerrainTile &t)
{
	if (t.w <= 0 || t.h <= 0 || t.x < 0 || t.y < 0 || t.x + t.w > g.landLayout.w || t.y + t.h > g.landLayout.h ||
		t.texels.size() != static_cast<size_t>(t.w) * t.h)
		return;
	const D3D11_BOX box = {static_cast<UINT>(t.x), static_cast<UINT>(t.y), 0, static_cast<UINT>(t.x + t.w), static_cast<UINT>(t.y + t.h), 1};
	UINT pitch = 0;
	const void *texels = LandTexels(t.texels, pitch, t.w);
	ctx->UpdateSubresource(g.land, 0, &box, texels, pitch, 0);
	if (!g.water || t.water.empty() || t.water.size() != static_cast<size_t>(t.waterW) * t.waterH * 2 || t.waterX >= g.water->w || t.waterY >= g.water->h) return;
	const D3D11_BOX shown = {static_cast<UINT>(t.waterX), static_cast<UINT>(t.waterY), 0, static_cast<UINT>(std::min(t.waterX + t.waterW, g.water->w)),
		static_cast<UINT>(std::min(t.waterY + t.waterH, g.water->h)), 1};
	ctx->UpdateSubresource(g.farWater, 0, &shown, t.water.data(), static_cast<UINT>(t.waterW * 2), 0);
	g.waterDirty = true;
}

// Whether the game's addresses have room for `bytes` of the card's memory (a driver in a 32-bit process may map what it holds): the game keeps
// kAddressKeepForGame of them and this takes at most half of the rest (core/addrbudget.h).
bool AddressesFor(size_t bytes, const char *what)
{
	const AddressRoom room = AddressRoomNow();
	if (AddressRoomFor(room) >= bytes) return true;
	LogW("render", "world: %s (%zu MB) is not made: %u MB of the game's addresses are free (largest block %u MB) and the game keeps %u MB", what, bytes >> 20,
		static_cast<unsigned>(room.free >> 20), static_cast<unsigned>(room.largest >> 20), static_cast<unsigned>(kAddressKeepForGame >> 20));
	return false;
}

// The array of the land's strips near the camera, made the first time it is needed.
bool MakeNear()
{
	if (g.nearLand) return true;
	if (g.nearTried || g.landFormat == DXGI_FORMAT_UNKNOWN) return false;
	g.nearTried = true;
	if (!AddressesFor(static_cast<size_t>(kWorldNearW) * kWorldNearH * kWorldNearSlots * (g.landFormat == DXGI_FORMAT_B5G5R5A1_UNORM ? 2 : 4), "the land near the camera")) return false;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = kWorldNearW;
	td.Height = kWorldNearH;
	td.MipLevels = 1;
	td.ArraySize = kWorldNearSlots;
	td.Format = g.landFormat;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	if (FAILED(g.dev->CreateTexture2D(&td, nullptr, &g.nearLand)) || FAILED(g.dev->CreateShaderResourceView(g.nearLand, nullptr, &g.nearSrv))) {
		SafeRelease(g.nearLand);
		LogE("render", "world: the array of the land near the camera (%d strips) could not be made; only the far land is drawn", kWorldNearSlots);
		return false;
	}
	WorldTerrainNearMade();
	return true;
}

bool SetConstants(ID3D11DeviceContext *ctx, ID3D11Buffer *cb, const void *data, size_t size)
{
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(ctx->Map(cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return false;
	memcpy(map.pData, data, size);
	ctx->Unmap(cb, 0);
	return true;
}

void NoteTiming(int64_t ticks)
{
	Timing &t = g_timing;
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	if (!t.since) t.since = now.QuadPart;
	t.passes++;
	t.total += ticks;
	t.worst = std::max(t.worst, ticks);
	t.instances += g.spriteCount;
	if (now.QuadPart - t.since < 10 * t.freq) return;
	LogD("render",
		"world: %d passes in %.1f s, %.0f us on average and %.0f us at most to submit them (CPU time), %lld instances a pass, %lld pictures "
		"(%lld KB) put on the card, %lld strips of land near the camera",
		t.passes, static_cast<double>(now.QuadPart - t.since) / t.freq, 1e6 * static_cast<double>(t.total) / t.passes / t.freq,
		1e6 * static_cast<double>(t.worst) / t.freq, static_cast<long long>(t.instances / t.passes), static_cast<long long>(t.blobs),
		static_cast<long long>(t.blobBytes >> 10), static_cast<long long>(t.strips));
	t = Timing{t.freq, now.QuadPart};
}

// An array of the atlas, or the palettes (empty), made when its first picture comes.
bool MakePages(int array)
{
	if (g.atlas[array]) return true;
	// The first array is what the world is drawn with; the others come only while the game keeps its addresses.
	if (array > 0 && !AddressesFor(kAtlasArrayBytes, "an array of the objects' pictures")) return false;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = td.Height = kWorldAtlasSide;
	td.MipLevels = 1;
	td.ArraySize = kWorldAtlasArrayPages;
	td.Format = DXGI_FORMAT_R8_UINT;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	if (FAILED(g.dev->CreateTexture2D(&td, nullptr, &g.atlas[array])) ||
		FAILED(g.dev->CreateShaderResourceView(g.atlas[array], nullptr, &g.atlasSrv[array]))) {
		SafeRelease(g.atlas[array]);
		return false;
	}
	LogI("render", "world: pictures of the objects: array %d made, %d pages of %d x %d (%zu MB)", array, kWorldAtlasArrayPages, kWorldAtlasSide, kWorldAtlasSide,
		kAtlasArrayBytes >> 20);
	return true;
}

void UploadPicture(ID3D11DeviceContext *ctx, WorldSpriteBlob &b)
{
	const WorldAtlasCell &c = b.cell;
	const int stride = c.texels == kWorldTexelsMask ? (c.w + 7) / 8 : c.texels == kWorldTexelsRgb ? 2 * c.w : c.w;
	if (c.page >= kWorldAtlasPages || stride <= 0 || c.h <= 0 || c.x + stride > kWorldAtlasSide || c.y + c.h > kWorldAtlasSide ||
		b.texels.size() != static_cast<size_t>(stride) * c.h) {
		b.result = -1;
		return;
	}
	const int array = c.page / kWorldAtlasArrayPages;
	if (!MakePages(array)) {
		// What the card holds is all it will: the rest shares it.
		b.result = 0;
		if (g.atlasRoom > array * kWorldAtlasArrayPages) {
			g.atlasRoom = array * kWorldAtlasArrayPages;
			g.atlasFailed = array == 0;
			WorldSpritesSetRoom(g.atlasRoom);
			LogE("render", "world: no room for array %d of the objects' pictures, the card's or the game's addresses%s", array, array ? "" : "; the world is not drawn");
		}
		return;
	}
	const D3D11_BOX box = {c.x, c.y, 0, static_cast<UINT>(c.x + stride), static_cast<UINT>(c.y + c.h), 1};
	ctx->UpdateSubresource(g.atlas[array], D3D11CalcSubresource(0, c.page % kWorldAtlasArrayPages, 1), &box, b.texels.data(), static_cast<UINT>(stride), 0);
	g_timing.blobs++;
	g_timing.blobBytes += static_cast<int64_t>(b.texels.size());
}

// The pictures unpacked and the palettes made go to the card; those of a match gone are let go.
void PumpPictures(ID3D11DeviceContext *ctx, size_t most)
{
	WorldSpritesTake(most, g.uploads);
	if (g.uploads.epoch != g.epoch) {
		g.epoch = g.uploads.epoch;
		ReleaseAtlas();
	}
	if (!g.uploads.palettes.empty() && !g.palettes &&
		!MakeTexture(256, kWorldPaletteRows, DXGI_FORMAT_B8G8R8A8_UNORM, g.palettes, g.palettesSrv)) {
		static bool said = false;
		if (!said) LogE("render", "world: the texture of the palettes could not be made; the world is not drawn");
		said = true;
		g.atlasFailed = true;
	}
	if (g.palettes) {
		for (const WorldPaletteBlob &p : g.uploads.palettes) {
			if (p.row < 0 || p.row >= kWorldPaletteRows) continue;
			const D3D11_BOX box = {0, static_cast<UINT>(p.row), 0, 256, static_cast<UINT>(p.row + 1), 1};
			ctx->UpdateSubresource(g.palettes, 0, &box, p.bgra, sizeof(p.bgra), 0);
		}
	}
	g.uploads.palettes.clear();
	for (WorldSpriteBlob &b : g.uploads.blobs) UploadPicture(ctx, b);
	WorldSpritesUploaded(g.uploads);
}

// `count` instances of `stride` bytes into a dynamic vertex buffer that grows as needed.
bool FillInstances(ID3D11DeviceContext *ctx, ID3D11Buffer *&vb, UINT &room, const void *data, size_t count, UINT stride, UINT &drawn)
{
	drawn = 0;
	if (!count) return true;
	if (count > 1u << 20) count = 1u << 20;
	if (count > room || (room >= kInstancesKeep && count * 4 < room)) {
		SafeRelease(vb);
		room = 0;
		const UINT want = std::max(static_cast<UINT>(count + count / 2), 1024u);
		D3D11_BUFFER_DESC bd = {};
		bd.Usage = D3D11_USAGE_DYNAMIC;
		bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
		bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		bd.ByteWidth = want * stride;
		if (FAILED(g.dev->CreateBuffer(&bd, nullptr, &vb))) return false;
		room = want;
	}
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(ctx->Map(vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return false;
	memcpy(map.pData, data, count * stride);
	ctx->Unmap(vb, 0);
	drawn = static_cast<UINT>(count);
	return true;
}

// The explored grid with its edge softened: passes of 1-4-6-4-1, two
// of them over cells of 32 projected pixels, one over larger ones.
void SoftenExplored(const WorldFogGrid &grid, std::vector<uint8_t> &out)
{
	const int w = grid.cols, h = grid.rows;
	out = grid.explored;
	std::vector<uint8_t> across(out.size());
	for (int pass = grid.cell < 48 ? 2 : 1; pass > 0; pass--) {
		for (int y = 0; y < h; y++) {
			const uint8_t *in = &out[static_cast<size_t>(y) * w];
			uint8_t *to = &across[static_cast<size_t>(y) * w];
			for (int x = 0; x < w; x++) {
				const int l2 = in[std::max(0, x - 2)], l1 = in[std::max(0, x - 1)], r1 = in[std::min(w - 1, x + 1)], r2 = in[std::min(w - 1, x + 2)];
				to[x] = static_cast<uint8_t>((l2 + r2 + 4 * (l1 + r1) + 6 * in[x] + 8) >> 4);
			}
		}
		const auto row = [&](int y) { return &across[static_cast<size_t>(std::clamp(y, 0, h - 1)) * w]; };
		for (int y = 0; y < h; y++) {
			const uint8_t *u2 = row(y - 2), *u1 = row(y - 1), *in = row(y), *d1 = row(y + 1), *d2 = row(y + 2);
			uint8_t *to = &out[static_cast<size_t>(y) * w];
			for (int x = 0; x < w; x++) to[x] = static_cast<uint8_t>((u2[x] + d2[x] + 4 * (u1[x] + d1[x]) + 6 * in[x] + 8) >> 4);
		}
	}
}

// The explored grid (game/worldfog.h) and the texture of what is seen in its cells. Without a grid: no fog when the match does not shade
// what is unexplored, else the grid had before is kept (and without one nothing of the world is drawn).
void UpdateExplored(ID3D11DeviceContext *ctx, const WorldFogGrid *grid, bool shaded)
{
	if (!grid || grid->cols <= 0 || grid->rows <= 0 || grid->explored.size() != static_cast<size_t>(grid->cols) * grid->rows) {
		if (g.explored && !shaded) ReleaseFog();
		return;
	}
	if (grid->id == g.exploredId) return;
	if (grid->cols != g.fogCols || grid->rows != g.fogRows) {
		ReleaseFog();
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = grid->cols;
		td.Height = grid->rows;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_R8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
		const bool ok = MakeTexture(grid->cols, grid->rows, DXGI_FORMAT_R8_UNORM, g.explored, g.exploredSrv) &&
			SUCCEEDED(g.dev->CreateTexture2D(&td, nullptr, &g.seen)) && SUCCEEDED(g.dev->CreateShaderResourceView(g.seen, nullptr, &g.seenSrv)) &&
			SUCCEEDED(g.dev->CreateRenderTargetView(g.seen, nullptr, &g.seenRtv));
		if (!ok) {
			ReleaseFog();
			LogE("render", "world: the textures of the fog (%d x %d) could not be made", grid->cols, grid->rows);
			return;
		}
		g.fogCols = grid->cols;
		g.fogRows = grid->rows;
	}
	std::vector<uint8_t> soft;
	SoftenExplored(*grid, soft);
	ctx->UpdateSubresource(g.explored, 0, nullptr, soft.data(), static_cast<UINT>(grid->cols), 0);
	g.exploredId = grid->id;
	g.fogX0 = grid->x0;
	g.fogY0 = grid->y0;
	g.fogCell = grid->cell;
}

// The palettes of the scene (its pictures are on the card already, WorldGpuPump) and the strips near the camera go to the card, and the
// instances when new.
void PrepareFrame(ID3D11DeviceContext *ctx, const WorldFrame &frame, const WorldScene *scene)
{
	PumpPictures(ctx, 0);
	g.nearTaken.clear();
	WorldTerrainTakeNear(frame.serial, g.nearTaken);
	if (MakeNear()) {
		for (const WorldNearPiece &p : g.nearTaken) {
			if (p.slot < 0 || p.slot >= kWorldNearSlots || p.texels.size() != static_cast<size_t>(kWorldNearW) * kWorldNearH) continue;
			UINT pitch = 0;
			const void *texels = LandTexels(p.texels, pitch, kWorldNearW);
			ctx->UpdateSubresource(g.nearLand, D3D11CalcSubresource(0, p.slot, 1), nullptr, texels, pitch, 0);
			g_timing.strips++;
			if (!g.nearWater) continue;
			static const std::vector<uint8_t> none(static_cast<size_t>(kWorldNearW / kWaterNearScale) * (kWorldNearH / kWaterNearScale) * 2);
			ctx->UpdateSubresource(g.nearWater, D3D11CalcSubresource(0, p.slot, 1), nullptr, p.water.size() == none.size() ? p.water.data() : none.data(),
				kWorldNearW / kWaterNearScale * 2, 0);
		}
	}
	g.nearTaken.clear();
	if (frame.serial != g.frameSerial) {
		g.frameSerial = frame.serial;
		if (!FillInstances(ctx, g.landInstances, g.landRoom, frame.land.data(), frame.land.size(), sizeof(WorldLandStrip), g.landCount)) g.landCount = 0;
	}
	if (!scene) {
		g.spriteCount = g.viewerCount = g.zoneCount = g.armyCount = g.outlineCount = 0;
		g.sceneSerial = 0;
		return;
	}
	if (scene->serial == g.sceneSerial) return;
	g.sceneSerial = scene->serial;
	if (!FillInstances(ctx, g.sprites, g.spriteRoom, scene->sprites.data(), scene->sprites.size(), sizeof(WorldSprite), g.spriteCount))
		g.spriteCount = 0;
	if (!FillInstances(ctx, g.viewers, g.viewerRoom, scene->viewers.data(), scene->viewers.size(), sizeof(WorldViewer), g.viewerCount))
		g.viewerCount = 0;
	if (!FillInstances(ctx, g.zones, g.zoneRoom, scene->zones.data(), scene->zones.size(), sizeof(WorldZone), g.zoneCount)) g.zoneCount = 0;
	if (!FillInstances(ctx, g.armies, g.armyRoom, scene->armies.data(), scene->armies.size(), sizeof(WorldSprite), g.armyCount)) g.armyCount = 0;
	if (!FillInstances(ctx, g.outlines, g.outlineRoom, scene->outlines.data(), scene->outlines.size(), sizeof(WorldSprite), g.outlineCount))
		g.outlineCount = 0;
	UpdateExplored(ctx, scene->explored.get(), frame.fogShaded);
}

// What the viewers see now, into the fog's texture of it. False when it is not drawn (no vision or no grid).
bool DrawSeen(ID3D11DeviceContext *ctx, const WorldScene *scene)
{
	if (!scene || !scene->vision || !g.seenRtv) return false;
	ID3D11ShaderResourceView *none[3] = {};
	ctx->PSSetShaderResources(0, 3, none);
	const float clear[4] = {0, 0, 0, 0};
	ctx->ClearRenderTargetView(g.seenRtv, clear);
	if (g.viewerCount) {
		const SeenConstants c = {{g.fogX0, g.fogY0, 1.0f / g.fogCell, 181.0f / 256.0f}, {static_cast<float>(g.fogCols), static_cast<float>(g.fogRows), 0, 0}};
		if (!SetConstants(ctx, g.seenCb, &c, sizeof(c))) return false;
		ctx->OMSetRenderTargets(1, &g.seenRtv, nullptr);
		D3D11_VIEWPORT vp = {0, 0, static_cast<float>(g.fogCols), static_cast<float>(g.fogRows), 0, 1};
		ctx->RSSetViewports(1, &vp);
		ctx->RSSetState(nullptr);
		const UINT stride = sizeof(WorldViewer), offset = 0;
		ctx->IASetInputLayout(g.seenLayout);
		ctx->IASetVertexBuffers(0, 1, &g.viewers, &stride, &offset);
		ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
		ctx->VSSetShader(g.seenVs, nullptr, 0);
		ctx->PSSetShader(g.seenPs, nullptr, 0);
		ctx->VSSetConstantBuffers(0, 1, &g.seenCb);
		ctx->OMSetBlendState(g.brightest, nullptr, 0xffffffffu);
		ctx->DrawInstanced(4, g.viewerCount, 0, 0);
		ID3D11Buffer *nothing = nullptr;
		const UINT zero = 0;
		ctx->IASetVertexBuffers(0, 1, &nothing, &zero, &zero);
		ctx->IASetInputLayout(nullptr);
		ctx->OMSetBlendState(nullptr, nullptr, 0xffffffffu);
	}
	return true;
}

// Projected pixels to the back buffer's: scale across, offset and scale down. Past one back-buffer pixel a projected pixel the offset is whole, so every
// texel lands on the same back-buffer pixels as its neighbours.
void CameraConstant(float *out, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp)
{
	out[0] = cam.zx * t.scale;
	out[1] = t.marginX + (cam.mcx - cam.cx * cam.zx) * t.scale;
	out[2] = t.marginY + (cam.mcy - cam.cy * cam.zy) * t.scale;
	if (crisp) {
		out[1] = std::floor(out[1] + 0.5f);
		out[2] = std::floor(out[2] + 0.5f);
	}
	out[3] = cam.zy * t.scale;
}

// A camera at z on (cx, cy), the same along both axes.
void PutAt(WorldCamSample &cam, float z, float cx, float cy)
{
	cam.z = cam.zx = cam.zy = z;
	cam.stretched = false;
	cam.cx = cx;
	cam.cy = cy;
}

// How much of what begins to show at `from` is shown at z, all of it at `whole`.
float ShownAt(float z, float from, float whole) { return std::clamp((from - z) / (from - whole), 0.0f, 1.0f); }

// The frames of the water, and whether it moves, for the land's shaders.
void WaterConstant(float out[4], const WorldWaterNow &now)
{
	out[0] = static_cast<float>(now.shallow);
	out[1] = static_cast<float>(now.deep);
	out[2] = g.water ? 1.0f : 0.0f;
}

// The instances of `vb`: strips of land or (`sprites`) what WorldSprite says, `back` of the way to where each was before; with `army`
// above 0, their shapes alone, as strong as that. For the strips `back` is how many seconds since their scene, and `share` how strong they are.
void DrawInstances(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, ID3D11Buffer *vb, UINT count, bool sprites,
	float back = 0, float army = 0, const WorldWaterNow *water = nullptr, float share = 1)
{
	if (!vb || !count || (!sprites && !g.nearSrv)) return;
	SpriteConstants c = {};
	CameraConstant(c.cam, t, cam, crisp);
	c.ndc[0] = 2.0f / t.bbW;
	c.ndc[1] = -2.0f / t.bbH;
	c.ndc[2] = -1.0f;
	c.ndc[3] = 1.0f;
	c.look[0] = t.brightness;
	c.look[1] = crisp ? 1.0f : 0.0f;
	c.look[2] = back;
	c.look[3] = share;
	c.army[0] = army > 0 ? 1.0f : 0.0f;
	c.army[1] = army;
	if (water) WaterConstant(c.army, *water);
	if (!SetConstants(ctx, g.spriteCb, &c, sizeof(c))) return;
	const UINT stride = sprites ? sizeof(WorldSprite) : sizeof(WorldLandStrip), offset = 0;
	ctx->IASetInputLayout(sprites ? g.spriteLayout : g.stripLayout);
	ctx->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(sprites ? g.spriteVs : g.stripVs, nullptr, 0);
	ctx->PSSetShader(sprites ? g.spritePs : g.stripPs, nullptr, 0);
	ctx->VSSetConstantBuffers(0, 1, &g.spriteCb);
	ctx->PSSetConstantBuffers(0, 1, &g.spriteCb);
	ID3D11ShaderResourceView *srvs[1 + kWorldAtlasArrays] = {sprites ? g.palettesSrv : g.nearSrv};
	if (sprites) {
		std::copy(g.atlasSrv, g.atlasSrv + kWorldAtlasArrays, srvs + 1);
	}
	else {
		srvs[1] = g.nearWaterSrv;
		srvs[2] = g.shallowSrv;
		srvs[3] = g.deepSrv;
	}
	ctx->PSSetShaderResources(0, 1 + kWorldAtlasArrays, srvs);
	ID3D11SamplerState *samplers[3] = {crisp ? g.point : g.linear, crisp ? g.tiledPoint : g.tiled, g.linear};
	ctx->PSSetSamplers(0, 3, samplers);
	ctx->OMSetBlendState(g.premultiplied, nullptr, 0xffffffffu);
	ctx->DrawInstanced(4, count, 0, 0);
	ID3D11Buffer *nothing = nullptr;
	const UINT zero = 0;
	ctx->IASetVertexBuffers(0, 1, &nothing, &zero, &zero);
	ctx->IASetInputLayout(nullptr);
}

// The foam of the shores, at the frame of now.
void DrawFoam(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, const WorldWaterNow &now)
{
	if (!g.water || !g.shoreCount) return;
	SpriteConstants c = {};
	CameraConstant(c.cam, t, cam, crisp);
	c.ndc[0] = 2.0f / t.bbW;
	c.ndc[1] = -2.0f / t.bbH;
	c.ndc[2] = -1.0f;
	c.ndc[3] = 1.0f;
	c.look[0] = t.brightness;
	c.look[1] = crisp ? 1.0f : 0.0f;
	c.army[0] = static_cast<float>((kFoamFirstGroup + 2 * now.foam) * 16);
	if (!SetConstants(ctx, g.spriteCb, &c, sizeof(c))) return;
	const UINT stride = sizeof(WorldFoam), offset = 0;
	ctx->IASetInputLayout(g.foamLayout);
	ctx->IASetVertexBuffers(0, 1, &g.shores, &stride, &offset);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(g.foamVs, nullptr, 0);
	ctx->PSSetShader(g.foamPs, nullptr, 0);
	ctx->VSSetConstantBuffers(0, 1, &g.spriteCb);
	ctx->PSSetConstantBuffers(0, 1, &g.spriteCb);
	ID3D11ShaderResourceView *srvs[2] = {g.maskSrv, g.foamSrv};
	ctx->PSSetShaderResources(0, 2, srvs);
	ID3D11SamplerState *samplers[2] = {g.linear, crisp ? g.tiledPoint : g.tiled};
	ctx->PSSetSamplers(0, 2, samplers);
	ctx->OMSetBlendState(g.premultiplied, nullptr, 0xffffffffu);
	ctx->DrawInstanced(4, g.shoreCount, 0, 0);
	ID3D11Buffer *nothing = nullptr;
	const UINT zero = 0;
	ctx->IASetVertexBuffers(0, 1, &nothing, &zero, &zero);
	ctx->IASetInputLayout(nullptr);
}

bool FogReady() { return g.exploredSrv && g.fogCols > 0 && g.fogRows > 0; }

void DrawFog(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, bool seen)
{
	if (!FogReady()) return;
	FogConstants c = {};
	CameraConstant(c.cam, t, cam, crisp);
	c.grid[0] = g.fogX0;
	c.grid[1] = g.fogY0;
	c.grid[2] = 1.0f / (g.fogCell * g.fogCols);
	c.grid[3] = 1.0f / (g.fogCell * g.fogRows);
	c.opts[0] = seen ? 1.0f : 0.0f;
	c.opts[1] = kOutOfSight;
	c.opts[2] = 1.0f;
	c.dst[0] = -1;
	c.dst[1] = 1;
	c.dst[2] = 1;
	c.dst[3] = -1;
	if (!SetConstants(ctx, g.fogCb, &c, sizeof(c))) return;
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(g.fogVs, nullptr, 0);
	ctx->PSSetShader(g.fogPs, nullptr, 0);
	ctx->VSSetConstantBuffers(0, 1, &g.fogCb);
	ctx->PSSetConstantBuffers(0, 1, &g.fogCb);
	ID3D11ShaderResourceView *fog[2] = {g.exploredSrv, g.seenSrv};
	ctx->PSSetShaderResources(0, 2, fog);
	ctx->PSSetSamplers(0, 1, &g.linear);
	ctx->OMSetBlendState(g.multiply, nullptr, 0xffffffffu);
	ctx->Draw(4, 0);
}

// The textures of the shapes (the soldiers' and the buildings'), as large as the back buffer.
bool MakeShapes(int w, int h)
{
	if (g.shapesRtv && g.shapesW == w && g.shapesH == h) return true;
	// One that could not be made is not tried again with each frame.
	if (g.shapesW == w && g.shapesH == h) return false;
	ReleaseShapes();
	g.shapesW = w;
	g.shapesH = h;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = static_cast<UINT>(w);
	td.Height = static_cast<UINT>(h);
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
	const auto make = [&](ID3D11ShaderResourceView *&srv, ID3D11RenderTargetView *&rtv) {
		ID3D11Texture2D *texture = nullptr;
		const bool made = SUCCEEDED(g.dev->CreateTexture2D(&td, nullptr, &texture)) && SUCCEEDED(g.dev->CreateShaderResourceView(texture, nullptr, &srv)) &&
			SUCCEEDED(g.dev->CreateRenderTargetView(texture, nullptr, &rtv));
		SafeRelease(texture);
		return made;
	};
	bool ok = make(g.shapesSrv, g.shapesRtv) && make(g.outlineSrv, g.outlineRtv);
	td.Width = std::max(1u, td.Width / 2);
	td.Height = std::max(1u, td.Height / 2);
	ok = ok && make(g.closedSrv[0], g.closedRtv[0]) && make(g.closedSrv[1], g.closedRtv[1]);
	if (!ok) {
		ReleaseShapes();
		g.shapesW = w;
		g.shapesH = h;
		LogE("render", "world: the texture of the armies' shapes (%d x %d) could not be made; whose they are is not drawn", w, h);
	}
	return ok;
}

// The gaps of the buildings are closed at least and at most this far, in pixels of the screen: the pictures one is made of do not quite meet once
// they are smoothed.
const float kCloseLeast = 1.5f, kCloseMost = 11;

// The buildings' shapes without their gaps, to g.closedSrv[1].
void CloseShapes(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, float z)
{
	const float reach = std::clamp(kWorldCloseGaps * z * t.scale, kCloseLeast, kCloseMost);
	const int w = std::max(1, t.bbW / 2), h = std::max(1, t.bbH / 2);
	D3D11_VIEWPORT was = {};
	D3D11_RECT cut = {};
	UINT one = 1, oneCut = 1;
	ctx->RSGetViewports(&one, &was);
	ctx->RSGetScissorRects(&oneCut, &cut);
	const D3D11_VIEWPORT vp = {0, 0, static_cast<float>(w), static_cast<float>(h), 0, 1};
	const D3D11_RECT half = {cut.left / 2, cut.top / 2, std::min<LONG>(w, cut.right / 2 + 1), std::min<LONG>(h, cut.bottom / 2 + 1)};
	ctx->RSSetViewports(1, &vp);
	ctx->RSSetScissorRects(1, &half);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(g.closeVs, nullptr, 0);
	ctx->PSSetShader(g.closePs, nullptr, 0);
	ctx->PSSetConstantBuffers(0, 1, &g.ownedCb);
	ctx->PSSetSamplers(0, 1, &g.linear);
	ctx->OMSetBlendState(nullptr, nullptr, 0xffffffffu);
	for (int i = 0; i < 2; i++) {
		// Shrunk by a pixel more than it was grown: made at half the size, it must not come out of the shape's own edge.
		const float by = i ? reach + 1 : reach;
		OwnedConstants c = {};
		c.opts[0] = by / t.bbW;
		c.opts[1] = by / t.bbH;
		c.opts[2] = i ? 0.0f : 1.0f;
		c.more[0] = 1.0f / w;
		c.more[1] = 1.0f / h;
		ID3D11ShaderResourceView *none = nullptr;
		ctx->PSSetShaderResources(0, 1, &none);
		ctx->OMSetRenderTargets(1, &g.closedRtv[i], nullptr);
		ctx->PSSetShaderResources(0, 1, i ? &g.closedSrv[0] : &g.outlineSrv);
		if (SetConstants(ctx, g.ownedCb, &c, sizeof(c))) ctx->Draw(4, 0);
	}
	ID3D11ShaderResourceView *none = nullptr;
	ctx->PSSetShaderResources(0, 1, &none);
	ctx->RSSetViewports(1, &was);
	ctx->RSSetScissorRects(1, &cut);
}

// The soldiers' shapes and the buildings', each into its texture, with the viewport and the scissor already set: 1 when there are the
// soldiers', 2 the buildings', both or none.
int DrawShapes(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, float back)
{
	const float armies = g.armyCount ? ShownAt(cam.Far(), kWorldArmiesFromZ, kWorldArmiesWholeZ) : 0;
	const float buildings = g.outlineCount ? ShownAt(cam.Far(), kWorldArmiesFromZ, kWorldArmiesWholeZ) : 0;
	if ((armies <= 0 && buildings <= 0) || !MakeShapes(t.bbW, t.bbH)) return 0;
	const float clear[4] = {0, 0, 0, 0};
	ID3D11ShaderResourceView *none[3] = {};
	ctx->PSSetShaderResources(0, 3, none);
	int drawn = 0;
	if (armies > 0) {
		ctx->ClearRenderTargetView(g.shapesRtv, clear);
		ctx->OMSetRenderTargets(1, &g.shapesRtv, nullptr);
		DrawInstances(ctx, t, cam, crisp, g.armies, g.armyCount, true, back, 1);
		drawn |= 1;
	}
	if (buildings > 0) {
		ctx->ClearRenderTargetView(g.outlineRtv, clear);
		ctx->OMSetRenderTargets(1, &g.outlineRtv, nullptr);
		DrawInstances(ctx, t, cam, crisp, g.outlines, g.outlineCount, true, back, 1);
		CloseShapes(ctx, t, cam.z);
		drawn |= 2;
	}
	return drawn;
}

// The constants of the zones and the armies: a line so many logical pixels wide and so much of the tint.
OwnedConstants OwnedAt(const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, bool fogged, float line, float tint)
{
	OwnedConstants c = {};
	CameraConstant(c.cam, t, cam, crisp);
	if (fogged) {
		c.grid[0] = g.fogX0;
		c.grid[1] = g.fogY0;
		c.grid[2] = 1.0f / (g.fogCell * g.fogCols);
		c.grid[3] = 1.0f / (g.fogCell * g.fogRows);
	}
	c.opts[0] = line * std::max(t.scale, 0.75f);
	c.opts[1] = tint;
	c.opts[2] = t.brightness;
	c.opts[3] = fogged ? 1.0f : 0.0f;
	c.more[0] = 1.0f / t.bbW;
	c.more[1] = 1.0f / t.bbH;
	return c;
}

// On the land, or from afar the tint over what stands on it. The further the camera, the more there is of the line: the buildings inside
// say less then.
void DrawZones(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, bool over, bool fogged)
{
	const float shown = over ? ShownAt(cam.Far(), 0.16f, 0.06f) : ShownAt(cam.Far(), kWorldZonesFromZ, kWorldZonesWholeZ);
	if (!g.zoneCount || shown <= 0) return;
	const float away = ShownAt(cam.Far(), kWorldZonesFromZ, 0.06f), pixel = std::max(t.scale, 0.75f);
	OwnedConstants c = OwnedAt(t, cam, crisp, fogged, over ? 0 : 1.25f + 0.75f * away, over ? 0 : 0.55f + 0.4f * away);
	// Clear of the buildings by 12 projected pixels and one of the screen.
	c.more[2] = 12 * c.cam[0] + pixel;
	c.more[3] = shown;
	c.soft[0] = 14 * pixel;
	c.soft[1] = 4 * pixel;
	c.soft[2] = over ? 0 : 0.3f + 0.15f * away;
	c.soft[3] = over ? 0.14f : 0;
	if (!SetConstants(ctx, g.ownedCb, &c, sizeof(c))) return;
	const UINT stride = sizeof(WorldZone), offset = 0;
	ctx->IASetInputLayout(g.zoneLayout);
	ctx->IASetVertexBuffers(0, 1, &g.zones, &stride, &offset);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(g.zoneVs, nullptr, 0);
	ctx->PSSetShader(g.zonePs, nullptr, 0);
	ctx->VSSetConstantBuffers(0, 1, &g.ownedCb);
	ctx->PSSetConstantBuffers(0, 1, &g.ownedCb);
	if (fogged) ctx->PSSetShaderResources(0, 1, &g.exploredSrv);
	ctx->PSSetSamplers(0, 1, &g.linear);
	ctx->OMSetBlendState(g.premultiplied, nullptr, 0xffffffffu);
	ctx->DrawInstanced(4, g.zoneCount, 0, 0);
	ID3D11Buffer *nothing = nullptr;
	const UINT zero = 0;
	ctx->IASetVertexBuffers(0, 1, &nothing, &zero, &zero);
	ctx->IASetInputLayout(nullptr);
}

// The line round the shapes of `srv`, and so much of their colour inside; with `closed`, round these without their gaps.
void DrawArmies(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, bool fogged, ID3D11ShaderResourceView *srv, float line,
	float tint, float shown, ID3D11ShaderResourceView *closed = nullptr)
{
	OwnedConstants c = OwnedAt(t, cam, crisp, fogged, line, tint);
	c.more[2] = closed ? 1.0f : 0.0f;
	c.more[3] = shown;
	if (!SetConstants(ctx, g.ownedCb, &c, sizeof(c))) return;
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(g.armyVs, nullptr, 0);
	ctx->PSSetShader(g.armyPs, nullptr, 0);
	ctx->PSSetConstantBuffers(0, 1, &g.ownedCb);
	ID3D11ShaderResourceView *srvs[3] = {fogged ? g.exploredSrv : nullptr, srv, closed};
	ctx->PSSetShaderResources(0, 3, srvs);
	ctx->PSSetSamplers(0, 1, &g.linear);
	ctx->OMSetBlendState(g.premultiplied, nullptr, 0xffffffffu);
	ctx->Draw(4, 0);
	// Freed for the next frame's shapes.
	ID3D11ShaderResourceView *none[3] = {};
	ctx->PSSetShaderResources(0, 3, none);
}

void DrawRoutes(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, const std::vector<SupplyRoute> &routes, bool always)
{
	const float shown = always ? 1.0f : std::clamp((kWorldMarksFromZ - cam.Far()) * 10, 0.0f, 1.0f);
	if (routes.empty() || shown <= 0) return;
	std::vector<RouteInstance> ends;
	for (const SupplyRoute &r : routes) {
		ends.push_back({{static_cast<float>(r.ax), static_cast<float>(r.ay), static_cast<float>(r.bx), static_cast<float>(r.by)},
			(r.flows ? 0xff000000u : 0u) | (r.rgb & 0xff) << 16 | (r.rgb & 0xff00) | (r.rgb >> 16 & 0xff)});
	}
	if (!FillInstances(ctx, g.routes, g.routeRoom, ends.data(), ends.size(), sizeof(RouteInstance), g.routeCount)) return;
	SpriteConstants c = {};
	CameraConstant(c.cam, t, cam, false);
	c.ndc[0] = 2.0f / t.bbW;
	c.ndc[1] = -2.0f / t.bbH;
	c.ndc[2] = -1.0f;
	c.ndc[3] = 1.0f;
	c.look[0] = t.brightness;
	c.look[1] = std::max(t.scale, 0.5f);
	// From a dot to the next in 0.6 s.
	c.look[2] = static_cast<float>(GetTickCount64() % 2400) / 2400.0f;
	c.look[3] = shown;
	if (!SetConstants(ctx, g.spriteCb, &c, sizeof(c))) return;
	const UINT stride = sizeof(RouteInstance), offset = 0;
	ctx->IASetInputLayout(g.routeLayout);
	ctx->IASetVertexBuffers(0, 1, &g.routes, &stride, &offset);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(g.routeVs, nullptr, 0);
	ctx->PSSetShader(g.routePs, nullptr, 0);
	ctx->VSSetConstantBuffers(0, 1, &g.spriteCb);
	ctx->PSSetConstantBuffers(0, 1, &g.spriteCb);
	ctx->OMSetBlendState(g.premultiplied, nullptr, 0xffffffffu);
	ctx->DrawInstanced(4, g.routeCount, 0, 0);
	ID3D11Buffer *nothing = nullptr;
	const UINT zero = 0;
	ctx->IASetVertexBuffers(0, 1, &nothing, &zero, &zero);
	ctx->IASetInputLayout(nullptr);
}

// Dots of the back buffer, each with a dark rim of `rim` pixels.
void DrawDots(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const std::vector<RouteInstance> &dots, float rim)
{
	if (!FillInstances(ctx, g.dots, g.dotRoom, dots.data(), dots.size(), sizeof(RouteInstance), g.dotCount) || !g.dotCount) return;
	SpriteConstants c = {};
	c.ndc[0] = 2.0f / t.bbW;
	c.ndc[1] = -2.0f / t.bbH;
	c.ndc[2] = -1.0f;
	c.ndc[3] = 1.0f;
	c.look[0] = t.brightness;
	c.look[1] = rim;
	if (!SetConstants(ctx, g.spriteCb, &c, sizeof(c))) return;
	const UINT stride = sizeof(RouteInstance), offset = 0;
	ctx->IASetInputLayout(g.routeLayout);
	ctx->IASetVertexBuffers(0, 1, &g.dots, &stride, &offset);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(g.dotVs, nullptr, 0);
	ctx->PSSetShader(g.dotPs, nullptr, 0);
	ctx->VSSetConstantBuffers(0, 1, &g.spriteCb);
	ctx->PSSetConstantBuffers(0, 1, &g.spriteCb);
	ctx->OMSetBlendState(g.premultiplied, nullptr, 0xffffffffu);
	ctx->DrawInstanced(4, g.dotCount, 0, 0);
	ID3D11Buffer *nothing = nullptr;
	const UINT zero = 0;
	ctx->IASetVertexBuffers(0, 1, &nothing, &zero, &zero);
	ctx->IASetInputLayout(nullptr);
}

// The routes of what is selected (game/routedots.h), `px` pixels of the back buffer for each of the design.
void DrawUnitRoutes(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, const std::vector<UnitRoute> &routes, float px, bool endsOnly, bool looks)
{
	if (cam.z <= 0 || t.scale <= 0) return;
	float cc[4];
	CameraConstant(cc, t, cam, false);
	RouteDotView view;
	view.endsOnly = endsOnly;
	view.looks = looks;
	view.scaleX = cc[0];
	view.scaleY = cc[3];
	view.left = cc[1];
	view.top = cc[2];
	view.w = static_cast<float>(t.bbW);
	view.h = static_cast<float>(t.bbH);
	view.px = px;
	// As 0xAABBGGRR.
	const uint32_t color = 0xff000000u | (kRouteDotRgb & 0xff) << 16 | (kRouteDotRgb & 0xff00) | (kRouteDotRgb >> 16 & 0xff);
	std::vector<RouteInstance> dots;
	for (const RouteDot &d : LayRouteDots(routes, view)) dots.push_back({{d.x, d.y, d.r, d.arrow ? d.angle : kNoLook}, color});
	DrawDots(ctx, t, dots, RouteDotRim(view));
}

// The icons of the strategic map, at their points or over a soldier and as large as the game drew them there, on whole logical pixels. They
// show with the supply routes, but for those that show at any z. `back`: how much of the way to where the soldiers were before.
void DrawIcons(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, const std::vector<WorldIcon> &icons, float back)
{
	const float shown = std::clamp((kWorldMarksFromZ - cam.Far()) * 10, 0.0f, 1.0f);
	if (icons.empty() || t.scale <= 0) return;
	std::vector<WorldSprite> placed;
	placed.reserve(icons.size());
	for (const WorldIcon &i : icons) {
		WorldSprite s = i.sprite;
		const bool over = i.place == kIconOverUnit;
		const float x = over ? i.overX + i.backX * back : i.x, y = over ? i.overY + i.backY * back : i.y;
		s.x += std::floor(cam.mcx + (x - cam.cx) * cam.zx + 0.5f);
		s.y += std::floor(cam.mcy + (y - cam.cy) * cam.zy + 0.5f);
		if (i.place == kIconMinimapOnly) s.alpha = 0;
		else if (!i.always) s.alpha *= shown;
		placed.push_back(s);
	}
	std::vector<WorldSprite> drawn;
	for (size_t i = 0; i < icons.size(); i++) {
		const WorldSprite &a = placed[i];
		bool hidden = a.w <= 0 || a.alpha <= 0;
		for (size_t j = 0; !hidden && !icons[i].note && j < icons.size(); j++) {
			const WorldSprite &b = placed[j];
			hidden = !icons[j].note && b.alpha > 0 && icons[i].priority < icons[j].priority && a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
		}
		if (!hidden) drawn.push_back(a);
	}
	if (drawn.empty() || !FillInstances(ctx, g.marks, g.markRoom, drawn.data(), drawn.size(), sizeof(WorldSprite), g.markCount)) return;
	// A camera that shows logical pixels as they are.
	WorldCamSample screen = cam;
	PutAt(screen, 1, cam.mcx, cam.mcy);
	DrawInstances(ctx, t, screen, t.scale >= 0.999f, g.marks, g.markCount, true);
}

// The four sides of a rectangle (projected, exclusive), inside it: `w` wide those that go down and `h` those that go across.
void AddSides(std::vector<WorldSprite> &lines, float l, float t, float r, float b, float w, float h, uint32_t color)
{
	const float sides[4][4] = {{l, t, r - l, h}, {l, b - h, r - l, h}, {l, t, w, b - t}, {r - w, t, w, b - t}};
	for (const float (&side)[4] : sides) {
		WorldSprite s;
		s.x = side[0];
		s.y = side[1];
		s.w = std::max(side[2], w);
		s.h = std::max(side[3], h);
		s.kind = kSpriteFill;
		s.color = color;
		lines.push_back(s);
	}
}

// Where the map ends: a line of the interface's gold, two logical pixels wide, with a dark one inside it. It is within the map, so it is also
// seen where the camera stops at its edge.
void DrawMapEnd(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, const RECT &bounds)
{
	if (cam.z <= 0 || t.scale <= 0 || bounds.right <= bounds.left || bounds.bottom <= bounds.top) return;
	const float w = std::max(1.0f, t.scale) / (cam.zx * t.scale), h = std::max(1.0f, t.scale) / (cam.zy * t.scale);
	const float l = static_cast<float>(bounds.left), top = static_cast<float>(bounds.top), r = static_cast<float>(bounds.right), b = static_cast<float>(bounds.bottom);
	std::vector<WorldSprite> lines;
	AddSides(lines, l, top, r, b, 3 * w, 3 * h, 0xff000000u);
	// 0xAABBGGRR.
	AddSides(lines, l, top, r, b, 2 * w, 2 * h, 0xff5fa0c8u);
	if (!FillInstances(ctx, g.marks, g.markRoom, lines.data(), lines.size(), sizeof(WorldSprite), g.markCount)) return;
	DrawInstances(ctx, t, cam, crisp, g.marks, g.markCount, true);
}

// The game's selection box (projected, inclusive): its four sides in white, each a logical pixel wide (at least a pixel of the back
// buffer), over the world and its fog as the game drew it last in its map view.
void DrawBox(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, const float *box)
{
	if (cam.z <= 0 || t.scale <= 0) return;
	const float w = std::max(1.0f, t.scale) / (cam.zx * t.scale), h = std::max(1.0f, t.scale) / (cam.zy * t.scale);
	std::vector<WorldSprite> lines;
	AddSides(lines, box[0], box[1], box[2] + 1, box[3] + 1, w, h, 0xffffffffu);
	if (!FillInstances(ctx, g.marks, g.markRoom, lines.data(), lines.size(), sizeof(WorldSprite), g.markCount)) return;
	DrawInstances(ctx, t, cam, crisp, g.marks, g.markCount, true);
}

// What is about to be placed and the circle of its reach, of the newest scene and under the cursor as it is now: it must not trail behind it as
// the rest of the world, which is shown a little late.
void DrawPlacing(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, const WorldScene &scene, bool follows)
{
	if (scene.placing.empty() || cam.z <= 0) return;
	float dx = 0, dy = 0;
	int x = 0, y = 0;
	if (follows && DisplayGameCursor(x, y)) {
		float wx = 0, wy = 0;
		WorldCamToWorld(cam, static_cast<float>(x), static_cast<float>(y), wx, wy);
		dx = std::floor(wx) - scene.placingX;
		dy = std::floor(wy) - scene.placingY;
	}
	std::vector<WorldSprite> placed = scene.placing;
	for (WorldSprite &s : placed) {
		s.x += dx;
		s.y += dy;
	}
	if (!FillInstances(ctx, g.marks, g.markRoom, placed.data(), placed.size(), sizeof(WorldSprite), g.markCount)) return;
	DrawInstances(ctx, t, cam, crisp, g.marks, g.markCount, true);
}

void DrawQuad(ID3D11DeviceContext *ctx, const QuadConstants &c, ID3D11ShaderResourceView *srv, ID3D11BlendState *blend)
{
	if (!SetConstants(ctx, g.quadCb, &c, sizeof(c))) return;
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(g.quadVs, nullptr, 0);
	ctx->PSSetShader(g.quadPs, nullptr, 0);
	ctx->VSSetConstantBuffers(0, 1, &g.quadCb);
	ctx->PSSetConstantBuffers(0, 1, &g.quadCb);
	if (srv) ctx->PSSetShaderResources(0, 1, &srv);
	ctx->PSSetSamplers(0, 1, &g.linear);
	ctx->OMSetBlendState(blend, nullptr, 0xffffffffu);
	ctx->Draw(4, 0);
}

// The timers' letters on the card, made again when a text or their height changes (about once a second while they show).
bool MakeLabels(const std::vector<WorldTimer> &timers, int px)
{
	std::vector<std::string> texts;
	for (const WorldTimer &timer : timers) texts.push_back(timer.text);
	if (g.labelsPx == px && g.labelTexts == texts) return g.labelsSrv != nullptr;
	g.labelTexts = std::move(texts);
	g.labelsPx = px;
	SafeRelease(g.labelsSrv);
	if (!WorldLabelsMake(g.labelTexts, px, g.labels)) return false;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = static_cast<UINT>(g.labels.w);
	td.Height = static_cast<UINT>(g.labels.h);
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_IMMUTABLE;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	const D3D11_SUBRESOURCE_DATA data = {g.labels.pixels.data(), static_cast<UINT>(g.labels.w * 4), 0};
	ID3D11Texture2D *texture = nullptr;
	const bool ok = SUCCEEDED(g.dev->CreateTexture2D(&td, &data, &texture)) && SUCCEEDED(g.dev->CreateShaderResourceView(texture, nullptr, &g.labelsSrv));
	SafeRelease(texture);
	return ok;
}

// Each timer over its site, as tall on screen at any z as the names of the chat's marks, on whole pixels of the back buffer.
void DrawTimers(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, const std::vector<WorldTimer> &timers)
{
	if (timers.empty() || cam.Far() >= kWorldMarksFromZ) return;
	const float size = 15 * std::clamp(t.fh / 880.0f, 0.85f, 1.3f);
	if (!MakeLabels(timers, std::max(8, static_cast<int>(size * t.scale + 0.5f)))) return;
	float at[4];
	CameraConstant(at, t, cam, false);
	for (size_t i = 0; i < timers.size() && i < g.labels.cells.size(); i++) {
		const WorldLabels::Cell &cell = g.labels.cells[i];
		const float w = static_cast<float>(cell.w), h = static_cast<float>(g.labels.cellH);
		const float x = std::floor(timers[i].x * at[0] + at[1] - w / 2 + 0.5f), y = std::floor(timers[i].y * at[3] + at[2] - h - 8 * t.scale + 0.5f);
		if (x + w < 0 || y + h < 0 || x >= t.bbW || y >= t.bbH) continue;
		const float tw = static_cast<float>(g.labels.w), th = static_cast<float>(g.labels.h);
		const QuadConstants c = {{x * 2 / t.bbW - 1, 1 - y * 2 / t.bbH, (x + w) * 2 / t.bbW - 1, 1 - (y + h) * 2 / t.bbH},
			{cell.x / tw, cell.y / th, (cell.x + w) / tw, (cell.y + h) / th}, {tw, th, 0, t.brightness}, {1, 0, 0, 0}, {}};
		DrawQuad(ctx, c, g.labelsSrv, g.premultiplied);
	}
}

// What the scissor lets through: these logical pixels, exclusive.
void Within(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, int left, int top, int right, int bottom)
{
	const D3D11_RECT scissor = {std::max(0L, static_cast<LONG>(std::floor(t.marginX + left * t.scale))),
		std::max(0L, static_cast<LONG>(std::floor(t.marginY + top * t.scale))),
		std::min(static_cast<LONG>(t.bbW), static_cast<LONG>(std::ceil(t.marginX + right * t.scale))),
		std::min(static_cast<LONG>(t.bbH), static_cast<LONG>(std::ceil(t.marginY + bottom * t.scale)))};
	ctx->RSSetScissorRects(1, &scissor);
}

// A settlement just taken blinks this long, with rings of its new owner's colour round it.
const float kTakenSeconds = 4, kTakenBlink = 0.8f, kTakenRing = 1.0f;

// From R, G, B, A bytes to 0xRRGGBB.
uint32_t RgbOf(uint32_t color) { return (color & 255) << 16 | (color & 0xff00) | (color >> 16 & 255); }

// A picture (0xAARRGGBB, premultiplied) on the card, or null.
ID3D11ShaderResourceView *PictureSrv(const std::vector<uint32_t> &px, int w, int h)
{
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = static_cast<UINT>(w);
	td.Height = static_cast<UINT>(h);
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_IMMUTABLE;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	const D3D11_SUBRESOURCE_DATA data = {px.data(), static_cast<UINT>(w * 4), 0};
	ID3D11Texture2D *texture = nullptr;
	ID3D11ShaderResourceView *srv = nullptr;
	if (SUCCEEDED(g.dev->CreateTexture2D(&td, &data, &texture))) g.dev->CreateShaderResourceView(texture, nullptr, &srv);
	SafeRelease(texture);
	return srv;
}

// The mark of the heroes of this colour, a square of 2 * MinimapMarkReach(unit) pixels.
ID3D11ShaderResourceView *HeroMark(uint32_t color, float unit)
{
	if (g.heroUnit != unit) ReleaseHeroMarks();
	g.heroUnit = unit;
	for (const auto &mark : g.heroMarks) {
		if (mark.first == color) return mark.second;
	}
	const int half = MinimapMarkReach(unit), side = 2 * half;
	std::vector<uint32_t> px(static_cast<size_t>(side) * side);
	PutMinimapMark(px, side, side, static_cast<float>(half), static_cast<float>(half), kDotHero, unit, RgbOf(color));
	g.heroMarks.emplace_back(color, PictureSrv(px, side, side));
	return g.heroMarks.back().second;
}

// The settlements of the minimap on the card, over the supply routes, `w` x `h` pixels of the back buffer: made again when one of them changes.
bool MakePlaces(const std::vector<WorldDot> &dots, const std::vector<SupplyRoute> &routes, const MinimapPlace &m, int w, int h, float unit, double now)
{
	std::vector<WorldDot> places;
	for (const WorldDot &d : dots) {
		if (d.kind == kDotUnit || d.kind == kDotHero) continue;
		places.push_back(d);
		const double since = d.takenAt ? now - static_cast<double>(d.takenAt) / static_cast<double>(g_timing.freq) : kTakenSeconds;
		if (since < kTakenSeconds && std::fmod(since, kTakenBlink) < kTakenBlink / 2) places.back().color = 0xffffffffu;
	}
	const auto same = [](const WorldDot &a, const WorldDot &b) { return a.x == b.x && a.y == b.y && a.color == b.color && a.kind == b.kind && a.nobody == b.nobody; };
	const auto sameRoute = [](const SupplyRoute &a, const SupplyRoute &b) { return a.ax == b.ax && a.ay == b.ay && a.bx == b.bx && a.by == b.by && a.rgb == b.rgb; };
	if (w == g.placesW && h == g.placesH && std::equal(places.begin(), places.end(), g.places.begin(), g.places.end(), same) &&
		std::equal(routes.begin(), routes.end(), g.placesRoutes.begin(), g.placesRoutes.end(), sameRoute)) return g.placesSrv != nullptr;
	SafeRelease(g.placesSrv);
	g.places = std::move(places);
	g.placesRoutes = routes;
	g.placesW = w;
	g.placesH = h;
	if ((g.places.empty() && routes.empty()) || w <= 0 || h <= 0) return false;
	std::vector<uint32_t> px(static_cast<size_t>(w) * h);
	const auto atX = [&](float x) { return (x - m.bounds[0]) / (m.bounds[2] - m.bounds[0]) * w; };
	const auto atY = [&](float y) { return (y - m.bounds[1]) / (m.bounds[3] - m.bounds[1]) * h; };
	for (const SupplyRoute &r : routes) {
		PutMinimapRoute(px, w, h, atX(static_cast<float>(r.ax)), atY(static_cast<float>(r.ay)), atX(static_cast<float>(r.bx)), atY(static_cast<float>(r.by)), unit, r.rgb);
	}
	for (const WorldDot &d : g.places) {
		PutMinimapMark(px, w, h, std::round(atX(d.x)), std::round(atY(d.y)), d.kind, unit, RgbOf(d.color), d.nobody);
	}
	g.placesSrv = PictureSrv(px, w, h);
	return g.placesSrv != nullptr;
}

// The minimap: its land a little dimmed, for its marks to be read over it, under the same fog as the world; the player's supply
// routes that send something; the settlements, and the heroes over the soldiers, as marks of their owner's colour; the soldiers as dots of it; the way
// of what is selected; rings where
// something happens, each kind with its own; and the frame of what the camera shows.
void DrawMinimap(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, const WorldFrame &frame, bool seen)
{
	const MinimapPlace &m = frame.minimap;
	if (!m.on || t.scale <= 0 || cam.z <= 0) return;
	const MinimapBox &in = m.inner, &out = m.outer;
	const float unit = static_cast<float>(in.left - out.left) / kMinimapFrame;
	const bool crisp = t.scale >= 0.999f;
	// A camera that shows logical pixels as they are, and that of the minimap.
	WorldCamSample screen = cam, mini = cam;
	PutAt(screen, 1, cam.mcx, cam.mcy);
	PutAt(mini, m.z, (m.bounds[0] + m.bounds[2]) * 0.5f, (m.bounds[1] + m.bounds[3]) * 0.5f);
	mini.mcx = (in.left + in.right) * 0.5f;
	mini.mcy = (in.top + in.bottom) * 0.5f;
	mini.mw = static_cast<float>(in.W());
	mini.mh = static_cast<float>(in.H());
	const auto toX = [&](float x) { return mini.mcx + (x - mini.cx) * mini.z; };
	const auto toY = [&](float y) { return mini.mcy + (y - mini.cy) * mini.z; };
	const auto fill = [](float x, float y, float w, float h, uint32_t color) {
		WorldSprite s;
		s.x = x;
		s.y = y;
		s.w = w;
		s.h = h;
		s.color = color;
		return s;
	};
	std::vector<WorldSprite> marks;
	const auto draw = [&] {
		if (FillInstances(ctx, g.marks, g.markRoom, marks.data(), marks.size(), sizeof(WorldSprite), g.markCount)) DrawInstances(ctx, t, screen, crisp, g.marks, g.markCount, true);
		marks.clear();
	};
	// The frame: the interface's bronze between two dark lines. Colours are 0xAABBGGRR.
	const float l = static_cast<float>(out.left), top = static_cast<float>(out.top), r = static_cast<float>(out.right), b = static_cast<float>(out.bottom);
	Within(ctx, t, out.left, out.top, out.right, out.bottom);
	marks.push_back(fill(l, top, r - l, b - top, 0xff000000u));
	const float line = std::max(1.0f, std::round(unit)), band = std::max(1.0f, static_cast<float>(in.left - out.left) - 2 * line);
	AddSides(marks, l + line, top + line, r - line, b - line, band, band, 0xff4a80a4u);
	draw();

	Within(ctx, t, in.left, in.top, in.right, in.bottom);
	const WorldTerrainLayout &layout = g.landLayout;
	float cc[4];
	CameraConstant(cc, t, mini, false);
	// The land's shader looks at the water even when none of it moves.
	ID3D11ShaderResourceView *water[3] = {g.farWaterSrv, g.shallowSrv, g.deepSrv};
	ctx->PSSetShaderResources(1, 3, water);
	ctx->PSSetSamplers(1, 1, &g.tiled);
	const auto land = [&](ID3D11ShaderResourceView *srv, int w, int h, int scale) {
		const auto ndcX = [&](float p) { return (p * cc[0] + cc[1]) * 2.0f / t.bbW - 1.0f; };
		const auto ndcY = [&](float p) { return 1.0f - (p * cc[3] + cc[2]) * 2.0f / t.bbH; };
		const float fw = static_cast<float>(w), fh = static_cast<float>(h), s = static_cast<float>(scale);
		const QuadConstants c = {{ndcX(layout.x0), ndcY(layout.y0), ndcX(layout.x0 + fw * s), ndcY(layout.y0 + fh * s)}, {0, 0, 1, 1}, {fw, fh, 0, t.brightness * 0.85f},
			{1, 0, 0, 0}, {}, {}, {}, {}};
		DrawQuad(ctx, c, srv, g.premultiplied);
	};
	if (g.sketchSrv && layout.sketch) land(g.sketchSrv, layout.sketch->w, layout.sketch->h, layout.sketch->scale);
	land(g.landSrv, layout.w, layout.h, layout.scale);
	if (frame.fogShaded || seen) DrawFog(ctx, t, mini, false, seen);

	LARGE_INTEGER clock;
	QueryPerformanceCounter(&clock);
	const double now = g_timing.freq > 0 ? static_cast<double>(clock.QuadPart) / static_cast<double>(g_timing.freq) : 0;
	const WorldScene *scene = frame.scene.get();
	if (scene && scene->dots) {
		const float left = std::floor(t.marginX + in.left * t.scale + 0.5f), top_ = std::floor(t.marginY + in.top * t.scale + 0.5f);
		const int w = static_cast<int>(std::lround(in.W() * t.scale)), h = static_cast<int>(std::lround(in.H() * t.scale));
		if (MakePlaces(*scene->dots, frame.minimapRoutes, m, w, h, unit * t.scale, now)) {
			const float fw = static_cast<float>(w), fh = static_cast<float>(h);
			const QuadConstants c = {{left * 2 / t.bbW - 1, 1 - top_ * 2 / t.bbH, (left + fw) * 2 / t.bbW - 1, 1 - (top_ + fh) * 2 / t.bbH}, {0, 0, 1, 1}, {fw, fh, 0, t.brightness}, {1, 0, 0, 0}, {}, {}, {}, {}};
			DrawQuad(ctx, c, g.placesSrv, g.premultiplied);
		}
		std::vector<RouteInstance> rims, dots;
		for (const WorldDot &d : *scene->dots) {
			if (d.kind != kDotUnit) continue;
			const float px = t.marginX + toX(d.x) * t.scale, py = t.marginY + toY(d.y) * t.scale;
			const float radius = 1.4f * unit * t.scale, rim = 0.8f * std::max(1.0f, unit * t.scale);
			// All their rims under all of them: an army is one shape and not a heap of beads.
			rims.push_back({{px, py, radius + rim, kNoLook}, 0xff000000u});
			dots.push_back({{px, py, radius, kNoLook}, d.color});
		}
		rims.insert(rims.end(), dots.begin(), dots.end());
		DrawDots(ctx, t, rims, 0);
		const float half = static_cast<float>(MinimapMarkReach(unit * t.scale));
		for (const WorldDot &d : *scene->dots) {
			ID3D11ShaderResourceView *srv = d.kind == kDotHero ? HeroMark(d.color, unit * t.scale) : nullptr;
			if (!srv) continue;
			const float hx = std::round(t.marginX + toX(d.x) * t.scale), hy = std::round(t.marginY + toY(d.y) * t.scale);
			const QuadConstants c = {{(hx - half) * 2 / t.bbW - 1, 1 - (hy - half) * 2 / t.bbH, (hx + half) * 2 / t.bbW - 1, 1 - (hy + half) * 2 / t.bbH}, {0, 0, 1, 1},
				{2 * half, 2 * half, 0, t.brightness}, {1, 0, 0, 0}, {}, {}, {}, {}};
			DrawQuad(ctx, c, srv, g.premultiplied);
		}
	}
	if (frame.unitRoutes && frame.unitRoutesOnMinimap) DrawUnitRoutes(ctx, t, mini, *frame.unitRoutes, kMinimapRoutePx * unit * t.scale, frame.unitRoutesEnds, false);
	// A ring two pixels wide with a dark line round it (the red of an alarm may be over an army as red), small enough for the marks beside it to be
	// seen.
	const auto ring = [&](float x, float y, float radius, uint32_t color, float alpha) {
		for (int k = 0; k < 3; k++) {
			const float r = radius * unit + static_cast<float>(k);
			WorldSprite s = fill(std::round(toX(x) - r), std::round(toY(y) - r), std::round(2 * r), std::round(2 * r), k < 2 ? color : 0xff000000u);
			s.kind = kSpriteRing;
			s.alpha = alpha;
			marks.push_back(s);
		}
	};
	const auto beat = [now](double every) { return static_cast<float>(std::fmod(now, every) / every); };
	if (scene) {
		for (const WorldIcon &icon : scene->icons) {
			if (icon.note) ring(icon.x, icon.y, 5, 0xff46c8ffu, 1);
			else if (icon.alert == kAlertAttack) {
				// Two, one behind the other: what cannot wait.
				for (int k = 0; k < 2; k++) {
					const float step = std::fmod(beat(0.9) + 0.5f * k, 1.0f);
					ring(icon.x, icon.y, 4 + 7 * step, 0xff3a3affu, 1 - step * step);
				}
			}
			else if (icon.alert == kAlertPing) {
				const float step = beat(1.3);
				ring(icon.x, icon.y, 3, icon.color, 1);
				ring(icon.x, icon.y, 3 + 6 * step, icon.color, 1 - step * step);
			}
			else if (icon.alert == kAlertHunger) ring(icon.x, icon.y, 5, 0xff28a5ffu, 0.35f + 0.35f * std::fabs(2 * beat(2.4) - 1));
		}
		for (const WorldDot &d : scene->dots ? *scene->dots : std::vector<WorldDot>()) {
			const double since = d.takenAt && g_timing.freq > 0 ? now - static_cast<double>(d.takenAt) / static_cast<double>(g_timing.freq) : kTakenSeconds;
			if (since >= kTakenSeconds) continue;
			const float step = static_cast<float>(std::fmod(since, kTakenRing) / kTakenRing);
			ring(d.x, d.y, 5 + 6 * step, d.color, 1 - step * step);
		}
	}
	// What the camera shows, never too small to be found.
	const float least = 8 * unit, hw = std::max(least * 0.5f, 0.5f * cam.mw / cam.z * m.z), hh = std::max(least * 0.36f, 0.5f * cam.mh / cam.z * m.z);
	const float x = toX(cam.cx), y = toY(cam.cy), white = std::max(1.0f, std::round(unit));
	const float vl = std::round(std::max(x - hw, static_cast<float>(in.left))), vt = std::round(std::max(y - hh, static_cast<float>(in.top)));
	const float vr = std::round(std::min(x + hw, static_cast<float>(in.right))), vb = std::round(std::min(y + hh, static_cast<float>(in.bottom)));
	if (vr - vl > 2 && vb - vt > 2) {
		AddSides(marks, vl, vt, vr, vb, white + 1, white + 1, 0xff000000u);
		AddSides(marks, vl, vt, vr, vb, white, white, 0xffffffffu);
	}
	draw();
}
}

bool WorldGpuFits(const WorldFrame &frame, int fw, int fh)
{
	return frame.map.left >= 0 && frame.map.top >= 0 && frame.map.right <= fw && frame.map.bottom <= fh && frame.map.right > frame.map.left &&
		frame.map.bottom > frame.map.top;
}

void WorldGpuForget()
{
	ReleaseAll();
	g = Resources();
}

void WorldGpuPump(ID3D11Device *dev, ID3D11DeviceContext *ctx)
{
	if (!Ready(dev)) return;
	const uint64_t match = WorldZoomMatchSerial();
	if (match != g.match) {
		g.match = match;
		ReleaseMatch();
	}
	PumpPictures(ctx, kPicturesAFrame);
	if (g.landFormat == DXGI_FORMAT_UNKNOWN) return;
	g.landTaken.clear();
	const WorldTerrainLayout layout = WorldTerrainTake(g.landTaken, kLandStripsAFrame);
	if (layout.id != g.landLayout.id) {
		ReleaseLand();
		if (layout.id && layout.w > 0 && layout.h > 0) {
			g.landLayout = layout;
			g.waterTried = false;
			if (!MakeLand(ctx, layout)) NoLand(layout);
			else {
				const AddressRoom room = AddressRoomNow();
				LogI("render", "world: land texture %d x %d at 1:%d, %zu MB with its mips; the game's addresses free: %u MB (largest block %u MB)", layout.w, layout.h,
					layout.scale, static_cast<size_t>(layout.w) * layout.h * g.landTexelBytes / 3 * 4 >> 20, static_cast<unsigned>(room.free >> 20),
					static_cast<unsigned>(room.largest >> 20));
			}
		}
	}
	if (!g.land) return;
	if (layout.water != g.landLayout.water) {
		g.landLayout.water = layout.water;
		g.waterTried = false;
	}
	if (!g.waterTried) {
		g.waterTried = true;
		MakeWater(ctx, g.landLayout.water);
	}
	if (layout.sketch && layout.sketch != g.landLayout.sketch && !g.landWhole) {
		g.landLayout.sketch = layout.sketch;
		MakeSketchPicture(*layout.sketch);
	}
	for (const WorldTerrainTile &t : g.landTaken) {
		if (t.layout != g.landLayout.id) continue;
		UploadStrip(ctx, t);
		g.landStrips++;
		g.landDirty = true;
	}
	g.landTaken.clear();
	if (!g.landDirty) return;
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	const bool all = g.landStrips >= g.landLayout.tiles;
	if (!all && static_cast<double>(now.QuadPart - g.landMipsAt) < kLandMipsEverySeconds * static_cast<double>(g_timing.freq)) return;
	ctx->GenerateMips(g.landSrv);
	if (g.waterDirty) ctx->GenerateMips(g.farWaterSrv);
	g.waterDirty = false;
	g.landMipsAt = now.QuadPart;
	g.landDirty = false;
	if (all && !g.landWhole) {
		g.landWhole = true;
		SafeRelease(g.sketchSrv);
		g.landLayout.sketch.reset();
		LogD("render", "world: the land's %d strips are on the card", g.landStrips);
	}
}

bool WorldGpuDraw(ID3D11Device *dev, ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldFrame &frame, const WorldShown &shown,
	const WorldCamSample &cam, const float *box)
{
	if (!t.rtv || t.bbW <= 0 || t.bbH <= 0 || !cam.on || cam.z <= 0 || !Ready(dev) || !WorldGpuFits(frame, t.fw, t.fh)) return false;
	LARGE_INTEGER start;
	QueryPerformanceCounter(&start);
	const WorldScene *scene = shown.scene ? shown.scene.get() : frame.scene.get();
	PrepareFrame(ctx, frame, scene);
	const bool seen = DrawSeen(ctx, scene);
	// The match shades what is unexplored and there is no grid of it (yet, or it cannot be read or drawn): the world stays black.
	const bool blind = frame.fogShaded && !FogReady();
	// Without its fog, its land or its objects the world is not drawn: the game goes on drawing its own.
	if (blind || !g.landSrv || g.atlasFailed) return false;
	const bool crisp = !cam.stretched && cam.z * t.scale >= 0.999f;

	D3D11_VIEWPORT vp = {0, 0, static_cast<float>(t.bbW), static_cast<float>(t.bbH), 0, 1};
	ctx->RSSetViewports(1, &vp);
	ctx->RSSetState(g.scissor);
	Within(ctx, t, frame.map.left, frame.map.top, frame.map.right, frame.map.bottom);
	const int shapes = scene && scene->epoch == g.epoch ? DrawShapes(ctx, t, cam, crisp, shown.back) : 0;
	ctx->OMSetRenderTargets(1, &t.rtv, nullptr);

	const WorldTerrainLayout &l = g.landLayout;
	const float w = static_cast<float>(l.w) * l.scale, h = static_cast<float>(l.h) * l.scale;
	float cc[4];
	CameraConstant(cc, t, cam, crisp);
	{
		// Black round the map.
		const QuadConstants c = {{-1, 1, 1, -1}, {}, {}, {}, {0, 0, 0, 1}};
		DrawQuad(ctx, c, g.landSrv, nullptr);
	}
	{
		const auto ndcX = [&](float p) { return (p * cc[0] + cc[1]) * 2.0f / t.bbW - 1.0f; };
		const auto ndcY = [&](float p) { return 1.0f - (p * cc[3] + cc[2]) * 2.0f / t.bbH; };
		if (g.sketchSrv && l.sketch) {
			const float sw = static_cast<float>(l.sketch->w), sh = static_cast<float>(l.sketch->h), s = static_cast<float>(l.sketch->scale);
			const QuadConstants under = {{ndcX(l.x0), ndcY(l.y0), ndcX(l.x0 + sw * s), ndcY(l.y0 + sh * s)}, {0, 0, 1, 1}, {sw, sh, 0, t.brightness}, {1, 0, 0, 0}, {}, {}, {}, {}};
			DrawQuad(ctx, under, g.sketchSrv, g.premultiplied);
		}
		QuadConstants c = {{ndcX(l.x0), ndcY(l.y0), ndcX(l.x0 + w), ndcY(l.y0 + h)}, {0, 0, 1, 1},
			{static_cast<float>(l.w), static_cast<float>(l.h), 0, t.brightness}, {1, 0, 0, 0}, {}, {}, {l.x0, l.y0, w, h}, {}};
		WaterConstant(c.water, frame.water);
		if (g.water) {
			c.flow[0] = 1.0f / (static_cast<float>(g.water->w) * g.water->scale);
			c.flow[1] = 1.0f / (static_cast<float>(g.water->h) * g.water->scale);
		}
		ID3D11ShaderResourceView *water[3] = {g.farWaterSrv, g.shallowSrv, g.deepSrv};
		ctx->PSSetShaderResources(1, 3, water);
		ctx->PSSetSamplers(1, 1, crisp ? &g.tiledPoint : &g.tiled);
		DrawQuad(ctx, c, g.landSrv, g.premultiplied);
		if (cam.z > kWorldNearFromZ) {
			const float since = frame.landAt && g_timing.freq > 0 ? static_cast<float>(static_cast<double>(start.QuadPart - frame.landAt) / static_cast<double>(g_timing.freq)) : 0;
			DrawInstances(ctx, t, cam, crisp, g.landInstances, g.landCount, false, std::max(0.0f, since), 0, &frame.water, ShownAt(cam.z, kWorldNearFromZ, kWorldNearWholeZ));
		}
		DrawFoam(ctx, t, cam, crisp, frame.water);
		// Its fog comes over it as over the land.
		if (scene && scene->epoch == g.epoch) DrawZones(ctx, t, cam, crisp, false, false);
		// A scene of a match gone points at pictures that are no more.
		if (scene && scene->epoch == g.epoch) DrawInstances(ctx, t, cam, crisp, g.sprites, g.spriteCount, true, shown.back);
		if (frame.fogShaded || seen) DrawFog(ctx, t, cam, crisp, seen);
		const bool fogged = frame.fogShaded && FogReady();
		if (scene && scene->epoch == g.epoch) DrawZones(ctx, t, cam, crisp, true, fogged);
		// The buildings with a line alone, as the options' preview draws them; the soldiers with their colour inside too.
		if (shapes & 2) DrawArmies(ctx, t, cam, crisp, fogged, g.outlineSrv, kWorldBuildingLine, 0, ShownAt(cam.Far(), kWorldArmiesFromZ, kWorldArmiesWholeZ), g.closedSrv[1]);
		if (shapes & 1) DrawArmies(ctx, t, cam, crisp, fogged, g.shapesSrv, kWorldArmyLine, kWorldArmyTint, ShownAt(cam.Far(), kWorldArmiesFromZ, kWorldArmiesWholeZ));
		DrawMapEnd(ctx, t, cam, crisp, frame.bounds);
		if (frame.scene && frame.scene->epoch == g.epoch) DrawPlacing(ctx, t, cam, crisp, *frame.scene, frame.placingFollows);
		DrawRoutes(ctx, t, cam, frame.routes, false);
		DrawRoutes(ctx, t, cam, frame.caves, true);
		if (frame.unitRoutes) DrawUnitRoutes(ctx, t, cam, *frame.unitRoutes, std::max(t.scale, 0.5f), frame.unitRoutesEnds, true);
		DrawTimers(ctx, t, cam, frame.timers);
		if (scene && scene->epoch == g.epoch) DrawIcons(ctx, t, cam, scene->icons, shown.back);
		if (box) DrawBox(ctx, t, cam, crisp, box);
	}
	DrawMinimap(ctx, t, cam, frame, seen);
	ID3D11ShaderResourceView *none[1 + kWorldAtlasArrays] = {};
	ctx->PSSetShaderResources(0, 1 + kWorldAtlasArrays, none);
	ctx->RSSetState(nullptr);
	ctx->OMSetBlendState(g.premultiplied, nullptr, 0xffffffffu);
	LARGE_INTEGER end;
	QueryPerformanceCounter(&end);
	NoteTiming(end.QuadPart - start.QuadPart);
	return true;
}
