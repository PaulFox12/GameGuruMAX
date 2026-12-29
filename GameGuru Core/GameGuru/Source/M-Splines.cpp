//----------------------------------------------------
//--- GAMEGURU - M-Splines
//----------------------------------------------------

// GG: splines drawn on the terrain in the editor, edited in the 3D view while Edit Splines is on in Terrain Tools (Roads
// and Rivers). A spline is a list of nodes on the ground joined straight, smoothly (each node's tangent along its
// neighbours, each handle a third of its segment) or by Bezier handles. Nodes of different splines can share a junction
// (a T junction or a crossing): they keep one position, so dragging one drags them all. Saved with the level in map.spl
//
// In the 3D view:
// - click the terrain to add a node at the end (or the start, with the first node selected), and drag it while held;
//   while drawing (New Spline, or a node just added), a click on another spline's node or curve adds the next node there
//   joined to it, and on the spline's own other end closes it; Esc stops drawing
// - a dragged node (one being drawn too) snaps onto the line due north, south, east or west of a node beside it (along
//   its spline, or along a spline joined to it there) when within a few degrees of it (green lines show it), for roads
//   on a grid; dropped onto another spline's curve (a T junction) it goes where that line crosses the curve; Ctrl held
//   places it where the mouse is
// - Split at Node makes two splines joined there (Open at Node on a closed one); Merge and Connect join two into one
// - a layer's entities are the spline's own wherever they are moved (locked in the editor while Lock Placed Entities is
//   on): placed again with it, until detached (Detach Entities on the layer, Detach from <spline> on one selected)
// - drag a node, or a Bezier handle (Alt-drag breaks a handle pair apart)
// - a dragged node snaps to a node of another spline, or onto its curve (a node is inserted there), and joins it on
//   release; an end dropped on the spline's other end closes it; Alt-drag a joined node pulls it out of the junction
// - Shift+click the curve to insert a node, Ctrl+click a node to delete it
// - click the selected spline's curve to pick the segment between two nodes; Subdivide Segment splits it, Subdivide All
//   splits every segment, each into the chosen number of pieces
//
// A Road spline is baked into the terrain's own maps, so the level shows it anywhere: its sculpt heights (a smoothed,
// grade limited profile, flat across the carriageway, blended to the ground over the shoulders), its paint (a texture slot
// for the carriageway and optionally the shoulders), its grass (cleared) and its trees (hidden). What each texel held and
// what the bake wrote are kept, so a bake is undone by putting back only what still holds the bake's value: work done over
// a road afterwards stays. A changed road is baked again once the mouse is let go, with every spline joined to it: the
// joined ones are restored last first and baked in list order, a junction pins the later road to the earlier one's
// surface there, and a later road's shoulders leave an earlier road's carriageway alone. A River spline is baked the same
// way as a channel: a flat bed below the averaged ground (never rising downstream when Downhill Only), banks up to the
// ground, a tributary pinned to an earlier river's bed where they join. A baked river gets a water surface of its own
// (WickedCall_CreateWaterSurface, the Water Object shader) at its water depth above the bed (no higher than its lower bank,
// reaching to the banks and ending at the sea), flowing from the first node to the last, its look the
// main water's or its own; spline_waterheightat gives the water height anywhere (Lua GetWaterHeightAt), and the whole map
// navmesh keeps soldiers out of the river water as out of the sea. Where the river's slope changes sharply it is turbulent:
// white water and choppy, and it runs faster down a steep run (spline_riverturbulenceat, Lua GetRiverTurbulenceAt)

#include "stdafx.h"
#include "gameguru.h"
#include "M-Splines.h"

#include "..\Imgui\imgui.h"
#ifndef IMGUI_DEFINE_MATH_OPERATORS
#define IMGUI_DEFINE_MATH_OPERATORS
#endif
#include "..\Imgui\imgui_internal.h"
#include "..\Imgui\imgui_impl_win32.h"
#include "..\Imgui\imgui_gg_dx11.h"

#include "GGTerrain\GGTerrain.h"
#include "GGTerrain\GGTrees.h"
#include "GGTerrain\GGGrass.h"
#include ".\\..\..\\Guru-WickedMAX\\GPUParticles.h"

#include <vector>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <map>
#include <float.h>

extern bool bImGuiGotFocus;
extern bool bImGuiRenderTargetFocus;
extern bool bForceKey2;
extern bool bExternal_Entities_Window; // the object library
extern int iDisplayLibraryType, iDisplayLibrarySubType, iLibraryStingReturnToID, iSelectedLibraryStingReturnID;
extern cstr sSelectedLibrarySting;
extern ImVec2 renderTargetAreaPos;
extern ImVec2 renderTargetAreaSize;
bool Convert3DLineTo2D( float x1, float y1, float z1, float x2, float y2, float z2, ImVec2* pA, ImVec2* pB );
float BT_GetGroundHeight( unsigned long value, float x, float z );
extern int iCurrentTextureForPaint;
extern int sTerrainTexturesID[32]; // the Paint palette: each entry's image, and the texture slot it paints
extern int sTerrainSelectionID[32];

#define SPLINE_CURVE_LINEAR 0
#define SPLINE_CURVE_SMOOTH 1
#define SPLINE_CURVE_BEZIER 2

#define SPLINE_KIND_NONE 0
#define SPLINE_KIND_ROAD 1
#define SPLINE_KIND_RIVER 2
#define SPLINE_OFFER_RIVERS 0 // 0: a new spline can't be made a river (none are needed for now); a level's own still loads, bakes, draws and saves
#define SPLINE_KIND_FILL 3 // a point that paves the block round it: the roads' pavements carried on over it (Fill Block)

// a fill's own paving (a Fill Block's, or a Paved Area's inside)
#define SPLINE_FILLMODE_ROADS 0 // the pavements' textures carried on over it, each road's as far as the next's
#define SPLINE_FILLMODE_FILL 1 // its own past the pavements, which keep theirs
#define SPLINE_FILLMODE_BLOCK 2 // its own over the whole block, the pavements round it too
#define SPLINE_FILLGRID_LONGEST 0 // the block's pavements and fill tiled as one, square to its longest side
#define SPLINE_FILLGRID_WORLD 1 // square to the world
#define SPLINE_FILLGRID_ANGLE 2 // turned to Grid Angle

#define SPLINE_NODE_BROKEN 1 // the node's Bezier handles move apart
#define SPLINE_NODE_HOLDHEIGHT 2 // a road is built up or cut down to the node's height (its y) there; at a junction, every road meeting there

#define SPLINE_FILE_MAGIC 0x50534747 // 'GGSP'
#define SPLINE_FILE_VERSION 30 // 2: road settings and the bake; 3: river settings; 4: the river's water; 5: Raise Low Banks; 6: See Depth; 7: rapids; 8: Bank Foam; 9: placement layers; 10: layer names, keep apart, freeze, Calm River End; 11: Follow Slope; 12: a layer's name is its entity's unless set; 13: Jitter Across; 14: the preset; 15: each segment's curve; 16: Lay Flat; 17: Wade Depth; 18: road markings; 19: At Junctions; 20: Solid on Crests; 21: bank planting; 22: pavements; 23: Kerb Offset, each segment's pavements; 24: nothing new in the file: a level saved before it bakes its paved roads again once it is loaded (the ground out to the kerb); 25: each placed entity's slot, the slots left empty (detached); 26: a road's carriageway (none: kerbs and pavements only) and a closed road's inside paved, and the Fill Block kind; 27: a fill's own paving (its tile, over the fill or the whole block, its grid); 28: a road's asphalt wear; 29: its paving's wear, moss and relief; 30: its kerb stones' kind and width

#define SPLINE_MAP_SIZE 4096 // the terrain's sculpt, paint and grass maps over the editable area
#define SPLINE_UNITS_PER_M 39.37f

#define SPLINE_PICK_NODE 10.0f // pixels
#define SPLINE_PICK_CURVE 8.0f
#define SPLINE_SNAP_NODE 14.0f
#define SPLINE_SNAP_CURVE 10.0f
#define SPLINE_DRAW_LIFT 15.0f // drawn this far above the ground

struct sSplineNode
{
	float x = 0, y = 0, z = 0;
	float inX = 0, inZ = 0; // Bezier handles, offsets from the node on the ground plane
	float outX = 0, outZ = 0;
	int flags = 0;
	int junction = 0; // nodes of other splines with the same junction share this node's position
	int segCurve = -1; // the curve of the segment from this node to the next: SPLINE_CURVE_*, or -1 the spline's
	int segMark = -1; // the markings of the segment from this node to the next: SPLINE_SEGMARK_*, or -1 the road's
	int segPave = -1; // the pavements of the segment from this node to the next: SPLINE_PAVE_* bits, or -1 the road's
};

// a river's water over a terrain texel: its height, and how turbulent it is there (0-1)
struct sRiverTexel
{
	float height = 0;
	float turbulence = 0;
	float flowX = 0, flowZ = 0; // the current, units a second downstream
	float wade = 0; // the ground under it walkable this far down (the river's Wade Depth)
};

// a placement layer: copies of an entity along a road or a river, spacing apart, on its sides or its centre
#define SPLINE_SIDE_BOTH 0
#define SPLINE_SIDE_LEFT 1
#define SPLINE_SIDE_RIGHT 2
#define SPLINE_SIDE_ALTERNATE 3
#define SPLINE_SIDE_CENTRE 4
#define SPLINE_FACE_MIRRORED 0 // each side turned to face the other across it (as the Long Bien bridge's lamps)
#define SPLINE_FACE_ALONG 1
#define SPLINE_FACE_RANDOM 2

// a road's centre line (Markings)
#define SPLINE_MARK_NONE 0
#define SPLINE_MARK_DASHED 1
#define SPLINE_MARK_SOLID 2
#define SPLINE_MARK_DOUBLE 3
#define SPLINE_MARK_SOLIDDASHED 4 // solid on the left (seen from the first node), dashed on the right
// a road's lines where another road's carriageway crosses or joins it (At Junctions)
#define SPLINE_MARKJUNCTION_CONTINUE 0
#define SPLINE_MARKJUNCTION_STOP 1
#define SPLINE_MARKJUNCTION_GUIDE 2 // the centre and edge lines across it as short guide dashes (0.5 m, 0.5 m gaps)
// a segment's own markings over the road's
#define SPLINE_SEGMARK_ROAD -1
#define SPLINE_SEGMARK_NONE 0 // no lines
#define SPLINE_SEGMARK_SOLID 1 // the centre line solid (a bridge, a crest)
#define SPLINE_SEGMARK_DASHED 2 // the centre line dashed
// a road's pavements (Pavement), on its left and right as seen from its first node
#define SPLINE_PAVE_LEFT 1
#define SPLINE_PAVE_RIGHT 2
#define SPLINE_ENTITY_TAG 0x4E4C5053 // 'SPLN' in eleprof.iObjectReserved1; iObjectReserved2 the spline's id, 3 the layer
struct sSplineLayer
{
	char entity[260] = ""; // the .fpe, relative to the entity bank
	float spacing = 1213.0f;
	float start = 0.0f; // the first this far along
	float offset = 20.0f; // out from the edge (a road's carriageway, a river's bed), or across from the centre
	float turn = 0.0f; // degrees more
	float height = 0.0f;
	float scaleMin = 100.0f, scaleMax = 100.0f; // percent
	float jitter = 0.0f; // each moved up to this far along the spline, at random
	float minTurbulence = 0.0f; // a river: only where its water is at least this turbulent (rapids), 0 anywhere
	int side = SPLINE_SIDE_BOTH;
	int facing = SPLINE_FACE_MIRRORED;
	int enabled = 1;
	char name[64] = ""; // each placed one named this (else the entity's own name) with __01, __02 ... after it, on from the highest in the level
	float keepApart = 600.0f; // none placed this close to one another spline (earlier in the list) placed of the same entity
	int frozen = 0; // its entities stay as they are, no longer placed again
	int followSlope = 0; // each tilted to the ground under it (decals, flat things), else upright
	float jitterAcross = 0.0f; // each moved up to this far across, at random (cars spread over both lanes)
	int layFlat = 0; // the model turned onto its back first, a wall decal laid on the ground: 1 its face (-Z) up, 2 its back up
};

// an entity a layer placed, where it was put, and its slot along the layer (the count along it times two, plus 1 for the
// second side of two), -1 not known (placed before version 25)
struct sSplinePlaced
{
	int layer = 0;
	float x = 0, y = 0, z = 0;
	int slot = -1;
};

// a slot of a layer left empty: the entity placed there was detached (made an ordinary entity, kept where it is)
struct sSplineSkip
{
	int layer = 0;
	int slot = 0;
};

// a road's settings, in units (the panel shows metres)
struct sSplineRoad
{
	float width = 670.0f; // the carriageway (the Long Bien roadway, 17 m)
	float shoulder = 240.0f; // each side, blended from the road to the ground
	float smoothing = 1575.0f; // the profile is averaged over this length
	float maxGrade = 12.0f; // percent
	float crown = 0.0f; // the centre this far above the carriageway's edges
	float grassMargin = 40.0f; // grass cleared this far past the carriageway's edge
	float treeMargin = 80.0f; // trees hidden this far past it
	int material = 0; // terrain texture slot + 1 for the carriageway, 0 none
	int edgeMaterial = 0; // the same for the shoulders
	int autoApply = 1; // baked again when it changes
	// its painted lines (spline_markings), drawn into the terrain's pages rather than baked
	int markCentre = 0; // SPLINE_MARK_*
	int markCentreYellow = 0; // the centre line yellow, else white
	int markLanes = 1; // lanes each way, dashed lines between them
	int markEdges = 0; // solid edge lines
	int markEdgeYellow = 0;
	float markEdgeInset = 8.0f; // the edge lines this far in from the carriageway's edge (0.2 m)
	float markLineWidth = 3.94f; // the centre and lane lines (10 cm)
	float markEdgeWidth = 7.87f; // the edge lines (20 cm)
	float markDash = 118.1f; // a dash (3 m)
	float markGap = 354.3f; // and the gap after it (9 m)
	float markBendRadius = 0.0f; // the centre line solid where the road bends tighter than this, 0 never
	float markWear = 0.0f; // 0 fresh paint, 1 worn away in patches
	int markJunctions = 0; // SPLINE_MARKJUNCTION_*: its lines on another road's carriageway (a junction, a crossing)
	float markCrestSight = 0.0f; // the centre line solid where a driver can't see this far ahead over a crest, 0 never
	// its pavements (spline_buildpavechunk): kerbed walks along its sides, meshes with a tile entity's textures
	int paveSides = 0; // SPLINE_PAVE_* bits, 0 none
	float paveWidth = 98.4f; // out from the kerb (2.5 m)
	float paveKerb = 5.9f; // the kerb this high above the road's edge (15 cm)
	float paveRadius = 157.5f; // where roads meet, a corner's kerb turns on this radius (4 m)
	float paveTileSize = 39.37f; // the textures repeat this far (1 m)
	char paveTile[260] = ""; // the tile entity (.fpe, relative to the entity bank) its textures were taken from
	char paveColour[260] = ""; // the textures, as the tile's mesh was given them
	char paveNormal[260] = "";
	char paveSurface[260] = "";
	float paveInset = 0.0f; // the kerb this far in from the carriageway's edge (out from it if negative)
	int carriageway = 1; // 0 none: its kerbs, pavements and layers only, nothing baked or drawn between them (a kerbed path's or a plaza's edge)
	int paveFill = 0; // a closed road's inside paved (a Paved Area): its pavement on the inner side carried on over it
	// a fill's own paving: a Fill Block's (its point's spline), or a Paved Area's inside
	int fillMode = SPLINE_FILLMODE_ROADS; // SPLINE_FILLMODE_*
	int fillGrid = SPLINE_FILLGRID_LONGEST; // SPLINE_FILLGRID_*
	float fillAngle = 0.0f; // degrees, its rows' way from the world's x toward z (SPLINE_FILLGRID_ANGLE)
	float fillTileSize = 39.37f; // its own tile's textures repeat this far (1 m)
	char fillTile[260] = ""; // its own tile entity, as paveTile
	char fillColour[260] = "";
	char fillNormal[260] = "";
	char fillSurface[260] = "";
	int wearSame = 1; // its asphalt as worn as its lines (markWear), else by wearAsphalt
	float wearAsphalt = 0.0f; // 0 as painted, 1 faded, cracked and patched all over
	float wearPave = 0.5f; // its paving's (or a fill's own): 0 as its texture, 1 every stone stained, cracked or chipped
	float mossPave = 0.4f; // moss in its joints, 0 to 1
	float reliefPave = 1.0f; // how far its stones stand up: 0 flat, 1 as its normal map, up to 3
	char kerbKind[64] = ""; // its kerb stones (laid by the DX12 editor, kept here): a kind's name, "none", or "" the default
	float kerbStoneWidth = 0.0f; // their strip's width, 0 the kind's own
};
// the markings' settings, all of a road's from markCentre to markCrestSight
#define SPLINE_MARK_BYTES (offsetof( sSplineRoad, markCrestSight ) + sizeof(float) - offsetof( sSplineRoad, markCentre ))

// a river's settings, in units (the panel shows metres)
struct sSplineRiver
{
	float bedWidth = 600.0f; // the flat bed
	float depth = 240.0f; // the bed this far below the smoothed ground
	float banks = 400.0f; // each side, blended from the bed up to the ground
	float smoothing = 1575.0f; // the bed is averaged over this length
	float grassMargin = 120.0f; // grass cleared this far past the bed's edge
	float treeMargin = 160.0f; // trees hidden this far past it
	int bedMaterial = 0; // terrain texture slot + 1 for the bed, 0 none
	int bankMaterial = 0; // the same for the banks
	int downhill = 1; // the bed never rises from the first node to the last
	int autoApply = 1; // baked again when it changes
	float waterDepth = 180.0f; // the water surface this far above the bed
	int mainLook = 1; // the water looks like the main water (its colour, flow and waves), else as set here
	float colour[3] = { 0.04f, 0.08f, 0.17f };
	float clarity = 0.75f; // how much of the bed shows through in the shallows (1 - the water fog's minimum)
	float seeDepth = 11500.0f; // how deep the water is before its colour hides the bed (the water fog's max)
	float flow = 1.0f; // flow speed
	float waves = 1.0f; // wave distortion
	float foam = 0.3f; // foam where the water meets the banks, 0 none
	float ripples = 1.0f; // ripple size
	int raiseBanks = 1; // where the ground beside it is lower than the water, a bank is raised to hold it
	float rapids = 1.0f; // white water where the river's slope changes sharply (and a little on steep runs), 0 none
	float steepFlow = 1.5f; // how much faster the water runs on a steep slope, 0 the same everywhere
	int calmEnd = 1; // the rapids fade out before its last node (they always fade before the sea)
	float wadeDepth = 35.4f; // the navmesh walks its bed where the water is no deeper than this (0.9 m), 0 none of it
	// planting along its banks, baked with it
	int plantGrass = 0; // the grass (the grass brush's selectable types, + 1), 0 none
	float plantGrassFrom = -20.0f; // in a band from this far past the bed's edge (-0.5 m: into the shallows)
	float plantGrassTo = 120.0f; // to this far (3 m)
	float plantGrassCover = 0.8f; // how much of the band, in patches
	uint32_t plantTreeTypesLow = 0, plantTreeTypesHigh = 0; // the tree types, a bit each as the tree brush's; none: no trees
	int plantTreeScaleLow = 10, plantTreeScaleHigh = 245; // their scale range (0-255, as the tree brush's)
	float plantTreeSpacing = 591.0f; // about this far apart along each bank (15 m)
	float plantTreeFrom = 200.0f; // in a band from this far past the bed's edge (5 m)
	float plantTreeTo = 600.0f; // to this far (15 m)
};

// a terrain texel a bake wrote: what it held, and what the bake left there
#define SPLINE_TEXEL_CARRIAGEWAY 1
#define SPLINE_TEXEL_HEIGHT 2
#define SPLINE_TEXEL_MATERIAL 4
#define SPLINE_TEXEL_GRASS 8
struct sSplineBakeTexel
{
	uint16_t x = 0, z = 0;
	uint8_t flags = 0;
	uint8_t typeBefore = 0, typeAfter = 0;
	uint8_t matBefore = 0, matAfter = 0;
	uint8_t grassBefore = 0, grassAfter = 0;
	float heightBefore = 0, heightAfter = 0;
};

// a tree a bake hid: its slot and the tree that was in it
struct sSplineBakeTree
{
	uint32_t id = 0;
	float x = 0, z = 0;
	uint32_t data = 0;
};

// a sample of the centre line as baked: where, the surface there, and the pavement's flat beside the core
struct sSplineBakeSample
{
	float x, z, h, pad;
};

struct sSpline
{
	int id = 0;
	char name[64] = "";
	int kind = SPLINE_KIND_NONE;
	int curve = SPLINE_CURVE_SMOOTH;
	int closed = 0;
	std::vector<sSplineNode> nodes;
	sSplineRoad road;
	sSplineRiver river;
	float wetFraction = -1.0f; // a river: how much of its bed is below the level's water line, -1 not known yet
	uint64_t waterEntity = 0; // a river: its water surface (WickedCall_CreateWaterSurface), 0 none
	uint64_t waterShape = 0, waterLook = 0; // what the surface was built from, and the look it was given
	std::vector<std::pair<uint32_t, sRiverTexel>> waterTexels; // the terrain texels under its water, its height and turbulence there
	uint64_t bakedSignature = 0; // the spline as last baked (spline_signature)
	int bakeCount = 0; // bakes since the level loaded, so a bake again rebuilds the river's water
	float waterLowered = 0.0f; // a river: how much of it has its water lowered by a bank lower than the water
	std::vector<sSplineBakeTexel> baked;
	std::vector<sSplineBakeTree> bakedTrees;
	std::vector<sSplineBakeTree> plantedTrees; // the trees its bake planted (a river's banks), hidden again when it is taken out
	std::vector<sSplineBakeSample> bakedLine; // the centre line as baked (spline_bakeline), the kerb pass's surface and the brushes' Keep Off Roads and Rivers
	float bakedHalfCore = 0, bakedTreeMargin = 0; // the core's half width and Clear Trees as baked
	int bakedPass = 0; // the bake pass (spline_bakegroup) it was last baked in: a road at a junction baked this pass meets it
	int bakedBounds[4] = { 0, 0, -1, -1 }; // the texels its bake records cover (x, z, to x, z), for the records they were found over
	size_t bakedBoundsFor = (size_t)-1;
	std::vector<sSplineLayer> layers;
	std::vector<sSplinePlaced> placed;
	std::vector<sSplineSkip> skipped; // slots whose entity was detached: none placed there again
	uint64_t placedSignature = 0; // the layers and the bake they were placed for
	char preset[64] = ""; // the preset it was set from (Roads and Rivers' Preset), and its settings then: edited if they differ
	uint64_t presetSignature = 0;
};

struct sSplinePoint
{
	float x, y, z;
	int seg;
	float t;
};

std::vector<sSpline> g_Splines;
int g_iSplineSelected = -1;
int g_iSplineNodeSelected = -1;
int g_iSplineSegSelected = -1; // the segment from this node to the next, picked by clicking the selected spline's curve
int g_iSplinePieces = 2; // Subdivide splits a segment into this many
int g_iSplineNextID = 1;
int g_iSplineNextJunction = 1;
bool g_bSplineEditMode = false;
static int g_iSplineHarnessOpen = 0; // the automation harness's SPLINE_EDIT: 1 open the section with Edit Splines on, 2 close it
int g_iSplinePanelFrame = -10;

// the drag in progress: a node, or a node's handle (1 in, 2 out)
static int iDragSpline = -1, iDragNode = -1, iDragHandle = 0;
// where the dragged node would snap: a node of another spline, or a point on its curve (iSnapNode -1)
static int iSnapSpline = -1, iSnapNode = -1, iSnapSeg = -1;
static float fSnapT = 0, fSnapX = 0, fSnapY = 0, fSnapZ = 0;
// a dragged node lined up due north, south, east or west of nodes beside it: how many (0 to 2), and where those nodes are
static int iAxisGuides = 0;
static float fAxisGuideX[2] = { 0, 0 }, fAxisGuideZ[2] = { 0, 0 };
static int iAxisGuideAxis[2] = { 0, 0 }; // 1 an east-west line (z fixed), 0 a north-south one (x fixed)
// Connect to another spline's end: the next click on an end node joins the two with a new segment
static bool bConnectMode = false;
// Apply: this spline is baked now, whether or not it changed
static int iApplySpline = -1;
// the frame a level's splines were loaded: nothing is baked or placed again for a while after it, so a bake never runs on
// a level still settling (a bake at load captured the wrong ground under a road, and a re-place put its entities out of sight)
static int g_iSplineLoadFrame = -1000;
#define SPLINE_LOAD_SETTLE_FRAMES 60
// an undo or redo put these splines (ids) back as they were baked: they are baked now, whether or not they Update as I Edit
static std::unordered_set<int> g_SplineForceBake;
// the object library is open to pick a layer's entity
static bool g_bLibraryPickEntity = false;
// the last pavement texture picked was outside a Files folder (not used)
static bool g_bPaveTextureOutside = false;
// drawing: nodes are being added to the selected spline, so a click on another spline's node or curve joins it
static bool bDrawing = false;
static bool g_bSplineHoldNewNodes = false; // nodes added to a road hold the height where they are placed
// the rivers' water over the terrain texels (the highest where rivers meet), for the water height and the navmesh
static std::unordered_map<uint32_t, sRiverTexel> g_RiverWater;
// after a level load the water waits this many frames (and for the terrain), so the terrain has taken the level's settings
static int g_iSplineWaterWait = 0;

//
// The curve
//

static int spline_segments( const sSpline& s )
{
	int n = (int)s.nodes.size();
	if ( n < 2 ) return 0;
	return (s.closed && n > 2) ? n : n - 1;
}

static int spline_wrap( const sSpline& s, int i )
{
	int n = (int)s.nodes.size();
	return ((i % n) + n) % n;
}

static bool spline_isend( const sSpline& s, int i )
{
	if ( s.closed && s.nodes.size() > 2 ) return false;
	return i == 0 || i == (int)s.nodes.size() - 1;
}

// a node's handles as the curve uses them: none on a straight spline, along the neighbours on a smooth one
// the curve of the segment from node seg to the next: its own if set, else the spline's
static int spline_segcurve( const sSpline& s, int seg )
{
	if ( seg < 0 || seg >= (int)s.nodes.size() ) return s.curve;
	const int curve = s.nodes[ seg ].segCurve;
	return (curve >= SPLINE_CURVE_LINEAR && curve <= SPLINE_CURVE_BEZIER) ? curve : s.curve;
}

// a closed road with Fill Inside (a Paved Area): its pavement is on its inner side, whatever its sides are set to
static bool spline_isfillloop( const sSpline& s )
{
	return s.kind == SPLINE_KIND_ROAD && s.road.paveFill && s.closed && s.nodes.size() > 2;
}

// the side a closed road's inside is on, by the turn of its nodes (the right turning one way, the left the other)
static int spline_fillside( const sSpline& s )
{
	double a = 0;
	const size_t n = s.nodes.size();
	for ( size_t i = 0; i < n; i++ ) a += (double)s.nodes[ i ].x * s.nodes[ (i + 1) % n ].z - (double)s.nodes[ (i + 1) % n ].x * s.nodes[ i ].z;
	return a > 0 ? SPLINE_PAVE_RIGHT : SPLINE_PAVE_LEFT;
}

// a road's carriageway width (0 with none)
static float spline_carriage( const sSplineRoad& r )
{
	return r.carriageway ? r.width : 0.0f;
}

// a road segment's pavements (SPLINE_PAVE_* bits): its own if set, else the road's; none without a width
static int spline_segpave( const sSpline& s, int seg )
{
	if ( s.kind != SPLINE_KIND_ROAD || s.road.paveWidth <= 0 ) return 0;
	if ( spline_isfillloop( s ) ) return spline_fillside( s );
	const int own = seg >= 0 && seg < (int)s.nodes.size() ? s.nodes[ seg ].segPave : -1;
	return own >= 0 ? own : s.road.paveSides;
}

// the sides a road has a pavement on anywhere
static int spline_pavesides( const sSpline& s )
{
	if ( s.kind != SPLINE_KIND_ROAD || s.road.paveWidth <= 0 ) return 0;
	if ( spline_isfillloop( s ) ) return spline_fillside( s );
	int sides = s.road.paveSides;
	for ( const sSplineNode& node : s.nodes ) if ( node.segPave > 0 ) sides |= node.segPave;
	return sides;
}

// a node's handles: its in handle by the curve of the segment ending at it, its out handle by the one starting there
static void spline_handles( const sSpline& s, int i, float* pInX, float* pInZ, float* pOutX, float* pOutZ )
{
	*pInX = *pInZ = *pOutX = *pOutZ = 0;
	const int n = (int)s.nodes.size();
	const sSplineNode& p = s.nodes[ i ];
	const int inCurve = (i > 0 || (s.closed && n > 2)) ? spline_segcurve( s, spline_wrap( s, i - 1 ) ) : s.curve;
	const int outCurve = spline_segcurve( s, i );
	if ( inCurve == SPLINE_CURVE_BEZIER ) { *pInX = p.inX; *pInZ = p.inZ; }
	if ( outCurve == SPLINE_CURVE_BEZIER ) { *pOutX = p.outX; *pOutZ = p.outZ; }
	if ( (inCurve != SPLINE_CURVE_SMOOTH && outCurve != SPLINE_CURVE_SMOOTH) || n < 2 ) return;
	const bool bWrap = s.closed && n > 2;
	const sSplineNode& prev = (i > 0 || bWrap) ? s.nodes[ spline_wrap( s, i - 1 ) ] : p;
	const sSplineNode& next = (i < n - 1 || bWrap) ? s.nodes[ spline_wrap( s, i + 1 ) ] : p;
	float dx = next.x - prev.x, dz = next.z - prev.z;
	float len = sqrtf( dx * dx + dz * dz );
	if ( len < 0.001f ) return;
	dx /= len;
	dz /= len;
	const float before = sqrtf( (p.x - prev.x) * (p.x - prev.x) + (p.z - prev.z) * (p.z - prev.z) ) / 3.0f;
	const float after = sqrtf( (next.x - p.x) * (next.x - p.x) + (next.z - p.z) * (next.z - p.z) ) / 3.0f;
	if ( inCurve == SPLINE_CURVE_SMOOTH ) { *pInX = -dx * before; *pInZ = -dz * before; }
	if ( outCurve == SPLINE_CURVE_SMOOTH ) { *pOutX = dx * after; *pOutZ = dz * after; }
}

// a segment's four control points on the ground plane (x, z pairs)
static void spline_controls( const sSpline& s, int seg, float* c )
{
	const int ia = seg, ib = spline_wrap( s, seg + 1 );
	const sSplineNode& a = s.nodes[ ia ];
	const sSplineNode& b = s.nodes[ ib ];
	float aInX, aInZ, aOutX, aOutZ, bInX, bInZ, bOutX, bOutZ;
	spline_handles( s, ia, &aInX, &aInZ, &aOutX, &aOutZ );
	spline_handles( s, ib, &bInX, &bInZ, &bOutX, &bOutZ );
	c[0] = a.x; c[1] = a.z;
	c[2] = a.x + aOutX; c[3] = a.z + aOutZ;
	c[4] = b.x + bInX; c[5] = b.z + bInZ;
	c[6] = b.x; c[7] = b.z;
	if ( spline_segcurve( s, seg ) == SPLINE_CURVE_LINEAR )
	{
		c[2] = a.x + (b.x - a.x) / 3.0f; c[3] = a.z + (b.z - a.z) / 3.0f;
		c[4] = a.x + (b.x - a.x) * 2.0f / 3.0f; c[5] = a.z + (b.z - a.z) * 2.0f / 3.0f;
	}
}

static void spline_point( const sSpline& s, int seg, float t, float* pX, float* pZ )
{
	float c[8];
	spline_controls( s, seg, c );
	const float u = 1.0f - t;
	const float b0 = u * u * u, b1 = 3 * u * u * t, b2 = 3 * u * t * t, b3 = t * t * t;
	*pX = b0 * c[0] + b1 * c[2] + b2 * c[4] + b3 * c[6];
	*pZ = b0 * c[1] + b1 * c[3] + b2 * c[5] + b3 * c[7];
}

static float spline_groundy( float x, float z )
{
	return BT_GetGroundHeight( 0, x, z );
}

// points along the curve about spacing apart, each with its segment and place on it
static void spline_sample( const sSpline& s, float spacing, std::vector<sSplinePoint>& out )
{
	out.clear();
	const int segs = spline_segments( s );
	if ( segs == 0 )
	{
		if ( s.nodes.size() == 1 ) out.push_back( { s.nodes[0].x, spline_groundy( s.nodes[0].x, s.nodes[0].z ), s.nodes[0].z, 0, 0.0f } );
		return;
	}
	for ( int seg = 0; seg < segs; seg++ )
	{
		float c[8];
		spline_controls( s, seg, c );
		float polygon = 0;
		for ( int k = 0; k < 3; k++ ) polygon += sqrtf( (c[k*2+2] - c[k*2]) * (c[k*2+2] - c[k*2]) + (c[k*2+3] - c[k*2+1]) * (c[k*2+3] - c[k*2+1]) );
		int steps = (int)(polygon / spacing) + 1;
		if ( steps > 512 ) steps = 512;
		for ( int k = 0; k < steps; k++ )
		{
			sSplinePoint p;
			p.seg = seg;
			p.t = (float)k / steps;
			spline_point( s, seg, p.t, &p.x, &p.z );
			p.y = spline_groundy( p.x, p.z );
			out.push_back( p );
		}
	}
	sSplinePoint p;
	p.seg = segs - 1;
	p.t = 1.0f;
	spline_point( s, segs - 1, 1.0f, &p.x, &p.z );
	p.y = spline_groundy( p.x, p.z );
	out.push_back( p );
}

static float spline_length( const sSpline& s )
{
	std::vector<sSplinePoint> points;
	spline_sample( s, 200.0f, points );
	float len = 0;
	for ( size_t i = 1; i < points.size(); i++ ) len += sqrtf( (points[i].x - points[i-1].x) * (points[i].x - points[i-1].x) + (points[i].z - points[i-1].z) * (points[i].z - points[i-1].z) );
	return len;
}

//
// Editing
//

static void spline_modified( void )
{
	g.projectmodified = 1;
}

static int spline_new( void )
{
	sSpline s;
	s.id = g_iSplineNextID++;
	sprintf_s( s.name, 64, "Spline %d", s.id );
	g_Splines.push_back( s );
	return (int)g_Splines.size() - 1;
}

// moves a node, and every node sharing its junction
static void spline_movenode( int si, int ni, float x, float y, float z )
{
	sSplineNode& node = g_Splines[ si ].nodes[ ni ];
	const int junction = node.junction;
	node.x = x; node.y = y; node.z = z;
	if ( junction == 0 ) return;
	for ( sSpline& s : g_Splines )
	{
		for ( sSplineNode& other : s.nodes )
		{
			if ( other.junction == junction ) { other.x = x; other.y = y; other.z = z; }
		}
	}
}

// a junction's held height: the y of a node there holding its height (Hold Height on a junction holds every road meeting
// there, and is set on all its nodes); false when none does
static bool spline_junctionheld( int junction, float* pY )
{
	if ( !junction ) return false;
	for ( const sSpline& s : g_Splines )
		for ( const sSplineNode& node : s.nodes )
			if ( node.junction == junction && (node.flags & SPLINE_NODE_HOLDHEIGHT) ) { *pY = node.y; return true; }
	return false;
}

// the height a node keeps when it is moved: its own held height, or its junction's; false when it follows the ground
static bool spline_nodeheld( const sSplineNode& node, float* pY )
{
	if ( node.junction ) return spline_junctionheld( node.junction, pY );
	if ( node.flags & SPLINE_NODE_HOLDHEIGHT ) { *pY = node.y; return true; }
	return false;
}

// a junction left with only one node is no junction
static void spline_cleanjunctions( void )
{
	std::vector<int> counts( g_iSplineNextJunction + 1, 0 );
	for ( sSpline& s : g_Splines )
		for ( sSplineNode& node : s.nodes )
			if ( node.junction > 0 && node.junction <= g_iSplineNextJunction ) counts[ node.junction ]++;
	for ( sSpline& s : g_Splines )
		for ( sSplineNode& node : s.nodes )
			if ( node.junction > 0 && (node.junction > g_iSplineNextJunction || counts[ node.junction ] < 2) ) node.junction = 0;
}

// joins two nodes (and the junctions they are already in) into one junction at the second node's position
static void spline_join( int si, int ni, int sj, int nj )
{
	sSplineNode& a = g_Splines[ si ].nodes[ ni ];
	sSplineNode& b = g_Splines[ sj ].nodes[ nj ];
	int junction = b.junction ? b.junction : (a.junction ? a.junction : g_iSplineNextJunction++);
	const int oldA = a.junction, oldB = b.junction;
	for ( sSpline& s : g_Splines )
	{
		for ( sSplineNode& node : s.nodes )
		{
			if ( (oldA && node.junction == oldA) || (oldB && node.junction == oldB) ) node.junction = junction;
		}
	}
	a.junction = junction;
	b.junction = junction;
	spline_movenode( sj, nj, b.x, b.y, b.z );
}

// a smooth segment made a Bezier one with the handles it has: the same curve, whatever nodes come beside it
static void spline_freezesegment( sSpline& s, int seg )
{
	if ( seg < 0 || seg >= spline_segments( s ) || spline_segcurve( s, seg ) != SPLINE_CURVE_SMOOTH ) return;
	float c[8];
	spline_controls( s, seg, c );
	sSplineNode& a = s.nodes[ seg ];
	sSplineNode& b = s.nodes[ spline_wrap( s, seg + 1 ) ];
	a.outX = c[2] - c[0]; a.outZ = c[3] - c[1];
	b.inX = c[4] - c[6]; b.inZ = c[5] - c[7];
	a.segCurve = SPLINE_CURVE_BEZIER;
}

// true where a segment and the nodes either side of it lie on one line
static bool spline_straightat( const sSpline& s, int seg )
{
	const int n = (int)s.nodes.size();
	const bool bWrap = s.closed && n > 2;
	const sSplineNode& a = s.nodes[ seg ];
	const sSplineNode& b = s.nodes[ spline_wrap( s, seg + 1 ) ];
	const float dx = b.x - a.x, dz = b.z - a.z;
	const float len = sqrtf( dx * dx + dz * dz );
	if ( len < 0.001f ) return false;
	for ( int k = -1; k <= 2; k += 3 )
	{
		if ( !bWrap && (seg + k < 0 || seg + k >= n) ) continue;
		const sSplineNode& p = s.nodes[ spline_wrap( s, seg + k ) ];
		if ( fabsf( (p.x - a.x) * dz - (p.z - a.z) * dx ) / len > 0.05f ) return false;
	}
	return true;
}

// a node at t on the segment, the spline's shape kept: a smooth segment's handles come from the nodes beside it, so the
// segment and the smooth ones either side are made Bezier first (not on a straight stretch, where none would move), and
// a Bezier segment is split
static int spline_insertnode( int si, int seg, float t )
{
	sSpline& s = g_Splines[ si ];
	const int n = (int)s.nodes.size();
	const int ib = spline_wrap( s, seg + 1 );
	if ( !spline_straightat( s, seg ) )
	{
		spline_freezesegment( s, spline_wrap( s, seg - 1 ) );
		spline_freezesegment( s, seg );
		spline_freezesegment( s, ib );
	}
	float c[8];
	spline_controls( s, seg, c );
	sSplineNode node;
	spline_point( s, seg, t, &node.x, &node.z );
	node.y = spline_groundy( node.x, node.z );
	node.segCurve = s.nodes[ seg ].segCurve;
	node.segMark = s.nodes[ seg ].segMark;
	node.segPave = s.nodes[ seg ].segPave;
	if ( spline_segcurve( s, seg ) == SPLINE_CURVE_BEZIER )
	{
		auto lerp = [t]( float a, float b ) { return a + (b - a) * t; };
		const float q0x = lerp( c[0], c[2] ), q0z = lerp( c[1], c[3] );
		const float q1x = lerp( c[2], c[4] ), q1z = lerp( c[3], c[5] );
		const float q2x = lerp( c[4], c[6] ), q2z = lerp( c[5], c[7] );
		const float r0x = lerp( q0x, q1x ), r0z = lerp( q0z, q1z );
		const float r1x = lerp( q1x, q2x ), r1z = lerp( q1z, q2z );
		s.nodes[ seg ].outX = q0x - c[0]; s.nodes[ seg ].outZ = q0z - c[1];
		s.nodes[ ib ].inX = q2x - c[6]; s.nodes[ ib ].inZ = q2z - c[7];
		node.inX = r0x - node.x; node.inZ = r0z - node.z;
		node.outX = r1x - node.x; node.outZ = r1z - node.z;
	}
	const int at = (seg + 1 >= n) ? n : seg + 1;
	s.nodes.insert( s.nodes.begin() + at, node );
	spline_modified();
	return at;
}

// a segment split into pieces nodes apart; returns the index of the segment after it
static int spline_subdividesegment( int si, int seg, int pieces )
{
	for ( int k = 0; k < pieces - 1; k++ )
	{
		// the rest of the segment from the last split is split at its next share
		seg = spline_insertnode( si, seg, 1.0f / (float)(pieces - k) );
	}
	return seg + 1;
}

static void spline_deletenode( int si, int ni )
{
	sSpline& s = g_Splines[ si ];
	s.nodes.erase( s.nodes.begin() + ni );
	if ( s.nodes.size() < 3 ) s.closed = 0;
	spline_cleanjunctions();
	if ( g_iSplineSelected == si ) { g_iSplineNodeSelected = -1; g_iSplineSegSelected = -1; }
	spline_modified();
}

static void spline_unbake( int si );
static void spline_rebuildwatermap( void );
static void spline_unplace( sSpline& s, int onlyLayer = -1 );
static void spline_detachall( sSpline& s );

static void spline_deletespline( int si )
{
	spline_unplace( g_Splines[ si ] );
	spline_detachall( g_Splines[ si ] ); // a frozen layer's entities stay, as ordinary ones
	spline_unbake( si );
	if ( g_Splines[ si ].waterEntity ) WickedCall_DeleteWaterSurface( g_Splines[ si ].waterEntity );
	g_Splines[ si ].waterTexels.clear();
	g_Splines.erase( g_Splines.begin() + si );
	spline_rebuildwatermap();
	spline_cleanjunctions();
	g_iSplineSelected = -1;
	g_iSplineNodeSelected = -1;
	g_iSplineSegSelected = -1;
	spline_modified();
}

static void spline_reverse( sSpline& s )
{
	const int n = (int)s.nodes.size();
	std::vector<int> segCurves( n ), segMarks( n ), segPaves( n );
	for ( int i = 0; i < n; i++ ) segCurves[ i ] = s.nodes[ i ].segCurve;
	for ( int i = 0; i < n; i++ ) segMarks[ i ] = s.nodes[ i ].segMark;
	for ( int i = 0; i < n; i++ ) segPaves[ i ] = s.nodes[ i ].segPave;
	// a pavement's left is the right the other way along
	auto swapSides = []( int sides ) { return sides < 0 ? sides : ((sides & SPLINE_PAVE_LEFT) ? SPLINE_PAVE_RIGHT : 0) | ((sides & SPLINE_PAVE_RIGHT) ? SPLINE_PAVE_LEFT : 0); };
	std::reverse( s.nodes.begin(), s.nodes.end() );
	for ( int j = 0; j < n; j++ )
	{
		sSplineNode& node = s.nodes[ j ];
		std::swap( node.inX, node.outX );
		std::swap( node.inZ, node.outZ );
		// the segment from node j to the next was the one from old node n - 2 - j
		node.segCurve = segCurves[ spline_wrap( s, n - 2 - j ) ];
		node.segMark = segMarks[ spline_wrap( s, n - 2 - j ) ];
		node.segPave = swapSides( segPaves[ spline_wrap( s, n - 2 - j ) ] );
	}
	s.road.paveSides = swapSides( s.road.paveSides );
}

// Bezier handles from the smooth curve, or along the segments for a straight one, so switching to Bezier keeps the shape
static void spline_seedhandles( sSpline& s, int fromCurve )
{
	const int n = (int)s.nodes.size();
	std::vector<float> handles( n * 4, 0.0f );
	sSpline from = s;
	from.curve = fromCurve;
	for ( int i = 0; i < n; i++ )
	{
		if ( fromCurve == SPLINE_CURVE_SMOOTH )
		{
			spline_handles( from, i, &handles[i*4+0], &handles[i*4+1], &handles[i*4+2], &handles[i*4+3] );
		}
		else
		{
			const bool bWrap = s.closed && n > 2;
			if ( i > 0 || bWrap ) { const sSplineNode& p = s.nodes[ spline_wrap( s, i - 1 ) ]; handles[i*4+0] = (p.x - s.nodes[i].x) / 3.0f; handles[i*4+1] = (p.z - s.nodes[i].z) / 3.0f; }
			if ( i < n - 1 || bWrap ) { const sSplineNode& p = s.nodes[ spline_wrap( s, i + 1 ) ]; handles[i*4+2] = (p.x - s.nodes[i].x) / 3.0f; handles[i*4+3] = (p.z - s.nodes[i].z) / 3.0f; }
		}
	}
	for ( int i = 0; i < n; i++ )
	{
		s.nodes[i].inX = handles[i*4+0]; s.nodes[i].inZ = handles[i*4+1];
		s.nodes[i].outX = handles[i*4+2]; s.nodes[i].outZ = handles[i*4+3];
	}
}

// joins spline sj onto spline si at their ends ni and nj; bShared when the two ends are one point (a junction), else a new
// segment runs between them. The joined spline has si's curve, and no segment changes: sj's keep theirs (each that
// followed sj's curve given it as its own) and their handles, the segment on from a shared point too
static void spline_merge( int si, int ni, int sj, int nj, bool bShared )
{
	if ( si == sj ) return;
	spline_unplace( g_Splines[ si ] );
	spline_unplace( g_Splines[ sj ] );
	spline_detachall( g_Splines[ sj ] ); // the spline merged away: a frozen layer's entities stay, as ordinary ones
	spline_unbake( si );
	spline_unbake( sj );
	sSpline& a = g_Splines[ si ];
	sSpline b = g_Splines[ sj ];
	if ( b.curve != a.curve )
	{
		for ( sSplineNode& node : b.nodes ) if ( node.segCurve < 0 ) node.segCurve = b.curve;
	}
	if ( ni == 0 && a.nodes.size() > 1 ) spline_reverse( a );
	if ( nj != 0 ) spline_reverse( b );
	size_t first = 0;
	if ( bShared && !b.nodes.empty() )
	{
		sSplineNode& joint = a.nodes.back();
		joint.outX = b.nodes[0].outX;
		joint.outZ = b.nodes[0].outZ;
		joint.segCurve = b.nodes[0].segCurve;
		joint.segMark = b.nodes[0].segMark;
		joint.segPave = b.nodes[0].segPave;
		first = 1;
	}
	for ( size_t k = first; k < b.nodes.size(); k++ ) a.nodes.push_back( b.nodes[k] );
	if ( g_Splines[ sj ].waterEntity ) WickedCall_DeleteWaterSurface( g_Splines[ sj ].waterEntity );
	g_Splines.erase( g_Splines.begin() + sj );
	if ( si > sj ) si--;
	g_iSplineSelected = si;
	g_iSplineNodeSelected = -1;
	spline_cleanjunctions();
	spline_modified();
}

// a node at the end of the spline that is being drawn: its last node, or its first while that is selected
static int spline_addend( int si, float x, float y, float z )
{
	sSpline& s = g_Splines[ si ];
	sSplineNode node;
	node.x = x; node.y = y; node.z = z;
	int at = (int)s.nodes.size();
	if ( g_iSplineSelected == si && g_iSplineNodeSelected == 0 && s.nodes.size() > 1 ) at = 0;
	s.nodes.insert( s.nodes.begin() + at, node );
	if ( s.curve == SPLINE_CURVE_BEZIER )
	{
		// handles for the new node a third of the way to its neighbour
		sSplineNode& added = s.nodes[ at ];
		const sSplineNode& next = s.nodes[ at == 0 ? (s.nodes.size() > 1 ? 1 : 0) : at - 1 ];
		const float dx = (next.x - added.x) / 3.0f, dz = (next.z - added.z) / 3.0f;
		if ( at == 0 ) { added.outX = dx; added.outZ = dz; added.inX = -dx; added.inZ = -dz; }
		else { added.inX = dx; added.inZ = dz; added.outX = -dx; added.outZ = -dz; }
	}
	spline_modified();
	return at;
}

//
// The bake
//

// what a bake depends on: the spline's kind, shape, junctions and road settings
static uint64_t spline_signature( const sSpline& s )
{
	uint64_t h = 0xcbf29ce484222325ULL;
	auto mix = [&h]( const void* p, size_t bytes ) { const uint8_t* b = (const uint8_t*)p; for ( size_t i = 0; i < bytes; i++ ) { h ^= b[i]; h *= 0x100000001b3ULL; } };
	mix( &s.kind, sizeof(s.kind) );
	mix( &s.curve, sizeof(s.curve) );
	mix( &s.closed, sizeof(s.closed) );
	for ( const sSplineNode& node : s.nodes )
	{
		const float f[6] = { node.x, node.z, node.inX, node.inZ, node.outX, node.outZ };
		mix( f, sizeof(f) );
		mix( &node.junction, sizeof(node.junction) );
		mix( &node.segCurve, sizeof(node.segCurve) );
		if ( s.kind == SPLINE_KIND_ROAD && (node.flags & SPLINE_NODE_HOLDHEIGHT) ) mix( &node.y, sizeof(node.y) );
	}
	const sSplineRoad& r = s.road;
	const float rf[7] = { r.width, r.shoulder, r.smoothing, r.maxGrade, r.crown, r.grassMargin, r.treeMargin };
	const int ri[2] = { r.material, r.edgeMaterial };
	mix( rf, sizeof(rf) );
	mix( ri, sizeof(ri) );
	// a pavement's ground is baked flat under it (only with one, so a road without is as it was)
	if ( spline_pavesides( s ) )
	{
		mix( &r.paveSides, sizeof(r.paveSides) );
		mix( &r.paveWidth, sizeof(r.paveWidth) );
		mix( &r.paveInset, sizeof(r.paveInset) );
		for ( const sSplineNode& node : s.nodes ) mix( &node.segPave, sizeof(node.segPave) );
	}
	// no carriageway, or the inside paved (only then, so a road with neither is as it was)
	if ( !r.carriageway || r.paveFill ) { const int cf[2] = { r.carriageway, r.paveFill }; mix( cf, sizeof(cf) ); }
	const sSplineRiver& v = s.river;
	const float vf[6] = { v.bedWidth, v.depth, v.banks, v.smoothing, v.grassMargin, v.treeMargin };
	const int vi[3] = { v.bedMaterial, v.bankMaterial, v.downhill };
	mix( vf, sizeof(vf) );
	mix( vi, sizeof(vi) );
	if ( s.kind == SPLINE_KIND_RIVER )
	{
		mix( &v.raiseBanks, sizeof(v.raiseBanks) );
		if ( v.raiseBanks ) mix( &v.waterDepth, sizeof(v.waterDepth) );
		mix( &v.plantGrass, sizeof(sSplineRiver) - offsetof( sSplineRiver, plantGrass ) );
	}
	return h ? h : 1;
}

static void spline_texelbounds( int x, int z, float* pBounds )
{
	const float E = GGTerrain::GGTerrain_GetEditableSize();
	const float wx = ((float)x / SPLINE_MAP_SIZE * 2.0f - 1.0f) * E;
	const float wz = ((float)z / SPLINE_MAP_SIZE * 2.0f - 1.0f) * E;
	if ( wx < pBounds[0] ) pBounds[0] = wx;
	if ( wz < pBounds[1] ) pBounds[1] = wz;
	if ( wx > pBounds[2] ) pBounds[2] = wx;
	if ( wz > pBounds[3] ) pBounds[3] = wz;
}

// puts back what the spline's bake changed, where the bake's value is still there
static void spline_restore( sSpline& s, float* pBounds )
{
	float* pH = GGTerrain::GGTerrain_GetHeightEditMap();
	uint8_t* pT = GGTerrain::GGTerrain_GetHeightEditTypeMap();
	uint8_t* pM = GGTerrain::GGTerrain_GetMaterialMap();
	uint8_t* pG = GGGrass::GGGrass_GetGrassMap();
	for ( const sSplineBakeTexel& b : s.baked )
	{
		if ( b.x >= SPLINE_MAP_SIZE || b.z >= SPLINE_MAP_SIZE ) continue;
		const uint32_t hIndex = (SPLINE_MAP_SIZE - 1 - b.z) * SPLINE_MAP_SIZE + b.x;
		const uint32_t mIndex = b.z * SPLINE_MAP_SIZE + b.x;
		if ( (b.flags & SPLINE_TEXEL_HEIGHT) && pH && pT && pH[ hIndex ] == b.heightAfter && pT[ hIndex ] == b.typeAfter )
		{
			pH[ hIndex ] = b.heightBefore;
			pT[ hIndex ] = b.typeBefore;
		}
		if ( (b.flags & SPLINE_TEXEL_MATERIAL) && pM && pM[ mIndex ] == b.matAfter ) pM[ mIndex ] = b.matBefore;
		if ( (b.flags & SPLINE_TEXEL_GRASS) && pG && pG[ mIndex ] == b.grassAfter ) pG[ mIndex ] = b.grassBefore;
		spline_texelbounds( b.x, b.z, pBounds );
	}
	for ( const sSplineBakeTree& tree : s.bakedTrees )
	{
		GGTrees::GGTrees_ShowTree( tree.id, tree.x, tree.z, tree.data );
		const int ix = (int)((tree.x / GGTerrain::GGTerrain_GetEditableSize() * 0.5f + 0.5f) * SPLINE_MAP_SIZE);
		const int iz = (int)((tree.z / GGTerrain::GGTerrain_GetEditableSize() * 0.5f + 0.5f) * SPLINE_MAP_SIZE);
		spline_texelbounds( ix, iz, pBounds );
	}
	// the trees it planted, hidden again where they still stand as planted
	for ( const sSplineBakeTree& tree : s.plantedTrees )
	{
		GGTrees::GGTreeSlot slot;
		if ( GGTrees::GGTrees_GetTreeSlot( tree.id, &slot ) && slot.x == tree.x && slot.z == tree.z && (slot.data >> 8) == (tree.data >> 8) ) GGTrees::GGTrees_HideTree( tree.id );
		const int ix = (int)((tree.x / GGTerrain::GGTerrain_GetEditableSize() * 0.5f + 0.5f) * SPLINE_MAP_SIZE);
		const int iz = (int)((tree.z / GGTerrain::GGTerrain_GetEditableSize() * 0.5f + 0.5f) * SPLINE_MAP_SIZE);
		spline_texelbounds( ix, iz, pBounds );
	}
	s.baked.clear();
	s.bakedTrees.clear();
	s.plantedTrees.clear();
	s.bakedLine.clear();
}

struct sRoadSample
{
	float x, z, s, ground, h;
};

struct sRoadFoot
{
	float d, h; // at the texel's corner, where its height is (the height edit map's grid)
	int k;
	float dc; // at its centre, where its paint and grass are shown (the material and grass maps are read per texel)
	float pad; // the flat beside the core on its side (a road's pavement)
};

// the centre line about spacing apart with the ground along it (an earlier road's surface included), and the sample at
// each node; false when there is no line. With maxTurn (radians), a bend gets a sample at least each maxTurn of its turn
// (the control polygon's turning, which bounds the curve's): lines offset from it on a tight bend's outside were drawn as
// long chords cutting in from the kerb
static bool spline_centreline( const sSpline& sp, float spacing, std::vector<sRoadSample>& c, std::vector<int>& nodeSample, float maxTurn = 0.0f )
{
	c.clear();
	nodeSample.assign( sp.nodes.size(), -1 );
	const int segs = spline_segments( sp );
	if ( segs == 0 ) return false;
	for ( int seg = 0; seg < segs; seg++ )
	{
		float ctl[8];
		spline_controls( sp, seg, ctl );
		float polygon = 0;
		for ( int k = 0; k < 3; k++ ) polygon += sqrtf( (ctl[k*2+2] - ctl[k*2]) * (ctl[k*2+2] - ctl[k*2]) + (ctl[k*2+3] - ctl[k*2+1]) * (ctl[k*2+3] - ctl[k*2+1]) );
		int steps = (int)(polygon / spacing) + 1;
		if ( maxTurn > 0 )
		{
			float turn = 0;
			for ( int k = 0; k < 2; k++ )
			{
				const float ax = ctl[k*2+2] - ctl[k*2], az = ctl[k*2+3] - ctl[k*2+1];
				const float bx = ctl[k*2+4] - ctl[k*2+2], bz = ctl[k*2+5] - ctl[k*2+3];
				const float la = sqrtf( ax * ax + az * az ), lb = sqrtf( bx * bx + bz * bz );
				if ( la > 0.001f && lb > 0.001f ) turn += acosf( std::min( 1.0f, std::max( -1.0f, (ax * bx + az * bz) / (la * lb) ) ) );
			}
			steps = std::max( steps, (int)ceilf( turn / maxTurn ) );
		}
		if ( steps > 8192 ) steps = 8192;
		nodeSample[ seg ] = (int)c.size();
		for ( int k = 0; k < steps; k++ )
		{
			sRoadSample p;
			spline_point( sp, seg, (float)k / steps, &p.x, &p.z );
			c.push_back( p );
		}
	}
	sRoadSample last;
	spline_point( sp, segs - 1, 1.0f, &last.x, &last.z );
	const int lastNode = spline_wrap( sp, segs );
	if ( nodeSample[ lastNode ] < 0 ) nodeSample[ lastNode ] = (int)c.size();
	c.push_back( last );
	const int n = (int)c.size();
	if ( n < 2 ) return false;
	c[0].s = 0;
	for ( int i = 1; i < n; i++ ) c[i].s = c[i-1].s + sqrtf( (c[i].x - c[i-1].x) * (c[i].x - c[i-1].x) + (c[i].z - c[i-1].z) * (c[i].z - c[i-1].z) );
	for ( sRoadSample& p : c )
	{
		if ( !GGTerrain::GGTerrain_GetHeight( p.x, p.z, &p.ground, 1, 1 ) || p.ground != p.ground ) p.ground = spline_groundy( p.x, p.z );
	}
	return true;
}

// the ground averaged over a length into the profile
static void spline_smoothprofile( std::vector<sRoadSample>& c, float length )
{
	const int n = (int)c.size();
	std::vector<double> prefix( n + 1, 0.0 );
	for ( int i = 0; i < n; i++ ) prefix[ i + 1 ] = prefix[ i ] + c[i].ground;
	const float avgSpacing = c[ n - 1 ].s / (float)(n - 1);
	const int window = avgSpacing > 0 ? (int)(length * 0.5f / avgSpacing) : 0;
	for ( int i = 0; i < n; i++ )
	{
		const int a = std::max( 0, i - window ), b = std::min( n - 1, i + window );
		c[i].h = (float)((prefix[ b + 1 ] - prefix[ a ]) / (double)(b - a + 1));
	}
}

// 1 a road's pins correct its profile only near them (spline_pinprofile's fallLength); 0 the linear correction between pins
// as before 2026-11-05, for the harness's A/B (SPLINE_PROFILEMODE)
static int g_iSplineProfileMode = 1;
// between two of a road's pins further apart in height than its Max Grade climbs over the length between them, the road
// climbs evenly at the grade they need (SPLINE_GRADEFIX 0: the grade pass as before, which stepped the road at a pin)
static bool g_bSplineGradeFix = true;

// the profile held at the pins (sample, height). With fallLength 0 (rivers) each pin's correction is shifted linearly to the
// next pin's. Else (roads) a pin's correction fades out over fallLength from it (a smooth step), or over the stretch to the
// next pin where that is shorter, so a pin moves the road only near it and the averaged ground holds between: carried
// linearly over a long stretch, a pin's correction (negative where the average lifts the road near a climb) sank the road
// below a flat plain on the way to it (spline 1225, 11 cm). A held pin (pHeld by sample, Hold Height) keeps the linear ramp
// to its neighbours and its correction carried past the last pin, as before
static void spline_pinprofile( std::vector<sRoadSample>& c, std::vector<std::pair<int, float>>& pins, std::vector<char>& pinned,
	float fallLength = 0.0f, const std::vector<char>* pHeld = nullptr )
{
	const int n = (int)c.size();
	pinned.assign( n, 0 );
	std::sort( pins.begin(), pins.end() );
	pins.erase( std::unique( pins.begin(), pins.end(), []( const std::pair<int, float>& a, const std::pair<int, float>& b ) { return a.first == b.first; } ), pins.end() );
	if ( pins.empty() ) return;
	if ( g_iSplineProfileMode == 0 ) fallLength = 0.0f;
	std::vector<float> corr( n, 0.0f );
	// a pin's share of its correction at a distance from it along the stretch: held, linear over the stretch; else a smooth
	// step over fallLength or the stretch where shorter. A stretch of FLT_MAX is past the first or last pin
	auto share = [&]( int k, float d, float stretch )
	{
		const bool bHeld = pHeld && k < (int)pHeld->size() && (*pHeld)[ k ];
		const float len = bHeld ? stretch : std::min( fallLength, stretch );
		if ( len <= 0.0f ) return d <= 0.0f ? 1.0f : 0.0f;
		const float x = std::min( 1.0f, std::max( 0.0f, d / len ) );
		return bHeld ? 1.0f - x : 1.0f - x * x * (3.0f - 2.0f * x);
	};
	size_t pi = 0;
	for ( int i = 0; i < n; i++ )
	{
		while ( pi + 1 < pins.size() && pins[ pi + 1 ].first <= i ) pi++;
		const int ia = pins[ pi ].first;
		const float ca = pins[ pi ].second - c[ ia ].h;
		if ( fallLength <= 0.0f )
		{
			if ( i <= ia || pi + 1 >= pins.size() ) { corr[i] = ca; continue; }
			const int ib = pins[ pi + 1 ].first;
			const float cb = pins[ pi + 1 ].second - c[ ib ].h;
			const float span = c[ ib ].s - c[ ia ].s;
			corr[i] = span > 0 ? ca + (cb - ca) * (c[i].s - c[ ia ].s) / span : ca;
			continue;
		}
		if ( i < ia ) { corr[i] = ca * share( ia, c[ ia ].s - c[i].s, FLT_MAX ); continue; }
		if ( pi + 1 >= pins.size() ) { corr[i] = ca * share( ia, c[i].s - c[ ia ].s, FLT_MAX ); continue; }
		const int ib = pins[ pi + 1 ].first;
		const float cb = pins[ pi + 1 ].second - c[ ib ].h;
		const float span = c[ ib ].s - c[ ia ].s;
		corr[i] = ca * share( ia, c[i].s - c[ ia ].s, span ) + cb * share( ib, c[ ib ].s - c[i].s, span );
	}
	for ( int i = 0; i < n; i++ ) c[i].h += corr[i];
	for ( const auto& pin : pins ) { c[ pin.first ].h = pin.second; pinned[ pin.first ] = 1; }
}

// the shape across a spline: a core (a carriageway, a river bed) flat at the profile, edges (shoulders, banks) blended
// from it to the ground, textures on each, grass cleared and trees hidden within margins past the core's edge
struct sSplineShape
{
	float halfCore = 0, edge = 0, crown = 0;
	int coreMaterial = 0, edgeMaterial = 0;
	float grassMargin = 0, treeMargin = 0;
	float crest = 0; // above 0, the edges rise at least this far above the core before falling to lower ground (a river's raised banks)
	int plantGrass = 0; // a river's bank grass (selectable type + 1) in a band past the core, from plantFrom to plantTo, in patches
	float plantFrom = 0, plantTo = 0, plantCover = 0;
	float padLeft = 0, padRight = 0; // a flat this wide beside the core, at its edge's height, on each side (a road's pavements)
	const std::vector<float>* pPadLeft = nullptr; // or each centre line sample's (each segment's pavements), the widest above
	const std::vector<float>* pPadRight = nullptr;
};

// 0 to 1, a smooth noise about 1.5 m across, for the patches of a river's bank grass
static float spline_plantnoise( float x, float z )
{
	const float px = x / 60.0f, pz = z / 60.0f;
	const float cx = floorf( px ), cz = floorf( pz );
	auto hash = []( float a, float b )
	{
		uint32_t h = (uint32_t)(int32_t)a * 0x8DA6B343u ^ (uint32_t)(int32_t)b * 0xD8163841u;
		h ^= h >> 13; h *= 0x5BD1E995u; h ^= h >> 15;
		return (h & 0xFFFFFF) / 16777216.0f;
	};
	float fx = px - cx, fz = pz - cz;
	fx = fx * fx * (3 - 2 * fx);
	fz = fz * fz * (3 - 2 * fz);
	const float a = hash( cx, cz ), b = hash( cx + 1, cz ), c = hash( cx, cz + 1 ), e = hash( cx + 1, cz + 1 );
	return a + (b - a) * fx + (c - a) * fz + (a - b - c + e) * fx * fz;
}

// the footprint on the terrain's texels, and the writes
static void spline_bakeshape( sSpline& sp, const std::vector<sRoadSample>& c, const sSplineShape& shape, std::unordered_set<uint32_t>& protectedTexels, float* pBounds )
{
	float* pH = GGTerrain::GGTerrain_GetHeightEditMap();
	uint8_t* pT = GGTerrain::GGTerrain_GetHeightEditTypeMap();
	uint8_t* pM = GGTerrain::GGTerrain_GetMaterialMap();
	uint8_t* pG = GGGrass::GGGrass_GetGrassMap();
	const float E = GGTerrain::GGTerrain_GetEditableSize();
	const int n = (int)c.size();
	if ( !pH || !pT || E <= 0 || n < 2 || shape.halfCore < 0 ) return; // 0: a road with no carriageway, its pavements' ground still baked
	const float texel = E * 2.0f / SPLINE_MAP_SIZE;
	const float halfW = shape.halfCore;

	// every texel near the centre line (in one texel pieces), its distance and the profile there
	const float reach = halfW + std::max( shape.padLeft, shape.padRight ) + std::max( std::max( std::max( shape.edge, shape.grassMargin ), shape.treeMargin ), shape.plantGrass ? shape.plantTo : 0.0f );
	const float spacing = c[ n - 1 ].s / (float)(n - 1);
	const int step = std::max( 1, (int)(texel / std::max( 1.0f, spacing ) + 0.5f) );
	std::unordered_map<uint32_t, sRoadFoot> foot;
	foot.reserve( (size_t)(c[ n - 1 ].s / texel * (reach * 2.0f / texel + 2.0f)) + 64 );
	auto toTexel = [E]( float v ) { return (v / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE; };
	for ( int k = 0; k < n - 1; k += step )
	{
		const int k2 = std::min( n - 1, k + step );
		const sRoadSample& a = c[ k ];
		const sRoadSample& b = c[ k2 ];
		int ix0 = (int)floorf( toTexel( std::min( a.x, b.x ) - reach ) ), ix1 = (int)ceilf( toTexel( std::max( a.x, b.x ) + reach ) );
		int iz0 = (int)floorf( toTexel( std::min( a.z, b.z ) - reach ) ), iz1 = (int)ceilf( toTexel( std::max( a.z, b.z ) + reach ) );
		ix0 = std::max( 1, ix0 ); iz0 = std::max( 1, iz0 );
		ix1 = std::min( SPLINE_MAP_SIZE - 2, ix1 ); iz1 = std::min( SPLINE_MAP_SIZE - 2, iz1 );
		const float dx = b.x - a.x, dz = b.z - a.z;
		const float len2 = dx * dx + dz * dz;
		for ( int iz = iz0; iz <= iz1; iz++ )
		{
			const float wz = ((float)iz / SPLINE_MAP_SIZE * 2.0f - 1.0f) * E;
			for ( int ix = ix0; ix <= ix1; ix++ )
			{
				const float wx = ((float)ix / SPLINE_MAP_SIZE * 2.0f - 1.0f) * E;
				float t = len2 > 0 ? ((wx - a.x) * dx + (wz - a.z) * dz) / len2 : 0;
				t = std::min( 1.0f, std::max( 0.0f, t ) );
				const float px = a.x + dx * t - wx, pz = a.z + dz * t - wz;
				const float dist = sqrtf( px * px + pz * pz );
				// the texel's centre, half a texel on: the terrain shows its paint and grass there, so measured by the corner
				// a road's paint sat half a texel (a metre on an 8 km level) off its line, and off its placed lamps
				const float wxc = wx + texel * 0.5f, wzc = wz + texel * 0.5f;
				float tc = len2 > 0 ? ((wxc - a.x) * dx + (wzc - a.z) * dz) / len2 : 0;
				tc = std::min( 1.0f, std::max( 0.0f, tc ) );
				const float pxc = a.x + dx * tc - wxc, pzc = a.z + dz * tc - wzc;
				const float distc = sqrtf( pxc * pxc + pzc * pzc );
				if ( dist > reach && distc > reach ) continue;
				const uint32_t key = (uint32_t)iz * SPLINE_MAP_SIZE + (uint32_t)ix;
				// its side: right of the way along (as the layers' sides), left otherwise
				const bool bRight = dx * (wz - a.z) - dz * (wx - a.x) > 0;
				const std::vector<float>* pPads = bRight ? shape.pPadRight : shape.pPadLeft;
				const float pad = pPads ? (*pPads)[ k ] : (bRight ? shape.padRight : shape.padLeft);
				auto it = foot.find( key );
				if ( it == foot.end() ) foot[ key ] = { dist, a.h + (b.h - a.h) * t, k, distc, pad };
				else
				{
					if ( dist < it->second.d ) { it->second.d = dist; it->second.h = a.h + (b.h - a.h) * t; it->second.k = k; it->second.pad = pad; }
					if ( distc < it->second.dc ) it->second.dc = distc;
				}
			}
		}
	}

	// the core flat at the profile, the edges blended to the ground (not over an earlier road's carriageway), the
	// textures, the grass cleared
	std::vector<uint32_t> core;
	for ( const auto& entry : foot )
	{
		const uint32_t key = entry.first;
		const sRoadFoot& f = entry.second;
		const int ix = (int)(key % SPLINE_MAP_SIZE), iz = (int)(key / SPLINE_MAP_SIZE);
		const float wx = ((float)ix / SPLINE_MAP_SIZE * 2.0f - 1.0f) * E;
		const float wz = ((float)iz / SPLINE_MAP_SIZE * 2.0f - 1.0f) * E;
		const uint32_t hIndex = (SPLINE_MAP_SIZE - 1 - iz) * SPLINE_MAP_SIZE + ix;
		const uint32_t mIndex = key;
		const bool bCore = halfW > 0 && f.d <= halfW;
		const bool bProtected = !bCore && protectedTexels.count( key ) > 0;
		// a pavement's ground: flat at the core's edge, kept as the carriageway is from a later road's shoulders
		const bool bPad = !bCore && !bProtected && f.pad > 0 && f.d <= halfW + f.pad;
		sSplineBakeTexel b;
		b.x = (uint16_t)ix;
		b.z = (uint16_t)iz;
		b.heightBefore = pH[ hIndex ];
		b.typeBefore = pT[ hIndex ];
		b.matBefore = pM ? pM[ mIndex ] : 0;
		b.grassBefore = pG ? pG[ mIndex ] : 0;
		if ( bCore )
		{
			const float e = f.d / halfW;
			pH[ hIndex ] = GGTerrain::GGTerrain_HeightToEdit( f.h - shape.crown * e * e );
			pT[ hIndex ] = 1;
			b.flags |= SPLINE_TEXEL_CARRIAGEWAY | SPLINE_TEXEL_HEIGHT;
			core.push_back( key );
			GGTerrain::GGTerrain_DetailTakeOff( wx - texel * 0.5f, wz - texel * 0.5f, wx + texel * 0.5f, wz + texel * 0.5f );
		}
		else if ( bPad )
		{
			pH[ hIndex ] = GGTerrain::GGTerrain_HeightToEdit( f.h - shape.crown );
			pT[ hIndex ] = 1;
			b.flags |= SPLINE_TEXEL_CARRIAGEWAY | SPLINE_TEXEL_HEIGHT;
			core.push_back( key );
			GGTerrain::GGTerrain_DetailTakeOff( wx - texel * 0.5f, wz - texel * 0.5f, wx + texel * 0.5f, wz + texel * 0.5f );
		}
		else if ( f.d <= halfW + f.pad + shape.edge && !bProtected && shape.edge > 0 )
		{
			float ground = f.h;
			if ( !GGTerrain::GGTerrain_GetHeight( wx, wz, &ground, 1, 1 ) || ground != ground ) ground = f.h;
			else ground -= GGTerrain::GGTerrain_DetailAt( wx, wz );
			const float tt = (f.d - halfW - f.pad) / shape.edge;
			const float smooth = tt * tt * (3.0f - 2.0f * tt);
			const float from = f.pad > 0 ? f.h - shape.crown : f.h;
			float target = from + (ground - from) * smooth;
			const float crest = f.h + shape.crest;
			if ( shape.crest > 0 && ground < crest )
			{
				// a raised bank: up from the core to the crest over the first half of the edge, down to the ground over the rest
				const float u = tt < 0.5f ? tt * 2.0f : (tt - 0.5f) * 2.0f;
				const float s = u * u * (3.0f - 2.0f * u);
				target = tt < 0.5f ? f.h + (crest - f.h) * s : crest + (ground - crest) * s;
			}
			pH[ hIndex ] = GGTerrain::GGTerrain_HeightToEdit( target );
			pT[ hIndex ] = 1;
			b.flags |= SPLINE_TEXEL_HEIGHT;
		}
		// paint and grass by the texel's centre. Beside a pavement the road's own paint runs on under it past the kerb (a texel,
		// or half the pavement where it is narrower than two), so the terrain's blend from it to the edge material lies under
		// the pavement rather than along the foot of the kerb, and a kerbed corner's rounding shows the road, not the edge
		// (not over an earlier road's carriageway; harness SPLINE_PAVEPAINT 0 paints as before, for a comparison)
		extern bool g_bSplinePaintUnderPavement;
		const float underPavement = f.pad > 0 && g_bSplinePaintUnderPavement ? std::min( texel, f.pad * 0.5f ) : 0.0f;
		const bool bPaintCore = f.dc <= halfW || (f.dc <= halfW + underPavement && protectedTexels.count( key ) == 0);
		const bool bPaintProtected = !bPaintCore && protectedTexels.count( key ) > 0;
		if ( pM )
		{
			if ( bPaintCore && shape.coreMaterial > 0 ) { pM[ mIndex ] = (uint8_t)shape.coreMaterial; b.flags |= SPLINE_TEXEL_MATERIAL; }
			else if ( !bPaintCore && !bPaintProtected && shape.edgeMaterial > 0 && f.dc <= halfW + f.pad + shape.edge ) { pM[ mIndex ] = (uint8_t)shape.edgeMaterial; b.flags |= SPLINE_TEXEL_MATERIAL; }
		}
		if ( pG && f.dc <= halfW + f.pad + shape.grassMargin && !bPaintProtected )
		{
			pG[ mIndex ] &= 0x80;
			b.flags |= SPLINE_TEXEL_GRASS;
		}
		// a river's bank grass in its band, in patches, the type's variant for the ground's material as the grass brush picks
		// it (none where that material has none)
		if ( pG && shape.plantGrass > 0 && !bPaintProtected && f.dc >= halfW + shape.plantFrom && f.dc <= halfW + shape.plantTo && spline_plantnoise( wx, wz ) < shape.plantCover )
		{
			const uint32_t grass = GGGrass::GGGrass_GetRealIndex( (uint32_t)GGTerrain::GGTerrain_GetMaterialIndex( wx, wz ), (uint32_t)(shape.plantGrass - 1) );
			if ( grass < 46 )
			{
				GGGrass::GGGrass_UseType( grass );
				pG[ mIndex ] = (uint8_t)((pG[ mIndex ] & 0x80) | (grass + 2));
				b.flags |= SPLINE_TEXEL_GRASS;
			}
		}
		if ( b.flags & (SPLINE_TEXEL_HEIGHT | SPLINE_TEXEL_MATERIAL | SPLINE_TEXEL_GRASS) )
		{
			b.heightAfter = pH[ hIndex ];
			b.typeAfter = pT[ hIndex ];
			b.matAfter = pM ? pM[ mIndex ] : 0;
			b.grassAfter = pG ? pG[ mIndex ] : 0;
			sp.baked.push_back( b );
			spline_texelbounds( ix, iz, pBounds );
		}
	}
	for ( uint32_t key : core ) protectedTexels.insert( key );

	// the trees whose trunks stand within the tree margin of the core
	float minX = FLT_MAX, minZ = FLT_MAX, maxX = -FLT_MAX, maxZ = -FLT_MAX;
	for ( const sRoadSample& p : c ) { minX = std::min( minX, p.x ); minZ = std::min( minZ, p.z ); maxX = std::max( maxX, p.x ); maxZ = std::max( maxZ, p.z ); }
	const float treeReach = halfW + std::max( shape.padLeft, shape.padRight ) + shape.treeMargin;
	std::vector<GGTrees::GGTreeSlot> trees;
	// with the trees under the water line, on steep ground or in a flat area: hidden too, so they stay off the road when the
	// water line or a flat area changes
	GGTrees::GGTrees_GetTreesInRect( minX - treeReach - 200.0f, minZ - treeReach - 200.0f, maxX + treeReach + 200.0f, maxZ + treeReach + 200.0f, trees, true );
	for ( const GGTrees::GGTreeSlot& tree : trees )
	{
		// a tree kept from roads (a street tree planted on a pavement) stands whatever the margin
		if ( tree.data & GGTrees::GGTREES_FLAG_KEEPFROMROADS ) continue;
		const int ix = (int)(toTexel( tree.trunkX ) + 0.5f), iz = (int)(toTexel( tree.trunkZ ) + 0.5f);
		if ( ix < 0 || iz < 0 || ix >= SPLINE_MAP_SIZE || iz >= SPLINE_MAP_SIZE ) continue;
		auto it = foot.find( (uint32_t)iz * SPLINE_MAP_SIZE + (uint32_t)ix );
		if ( it == foot.end() ) continue;
		// the exact distance to the centre line near that texel's nearest piece
		float best = FLT_MAX, bestPad = 0;
		for ( int k = std::max( 0, it->second.k - step * 2 ); k < std::min( n - 1, it->second.k + step * 3 ); k++ )
		{
			const float dx = c[k+1].x - c[k].x, dz = c[k+1].z - c[k].z;
			const float len2 = dx * dx + dz * dz;
			float t = len2 > 0 ? ((tree.trunkX - c[k].x) * dx + (tree.trunkZ - c[k].z) * dz) / len2 : 0;
			t = std::min( 1.0f, std::max( 0.0f, t ) );
			const float px = c[k].x + dx * t - tree.trunkX, pz = c[k].z + dz * t - tree.trunkZ;
			const float dist = sqrtf( px * px + pz * pz );
			if ( dist < best )
			{
				best = dist;
				const bool bRight = dx * (tree.trunkZ - c[k].z) - dz * (tree.trunkX - c[k].x) > 0;
				const std::vector<float>* pPads = bRight ? shape.pPadRight : shape.pPadLeft;
				bestPad = pPads ? (*pPads)[ k ] : (bRight ? shape.padRight : shape.padLeft);
			}
		}
		if ( best > halfW + bestPad + shape.treeMargin + tree.diameter * 0.5f ) continue;
		GGTrees::GGTrees_HideTree( tree.id );
		sSplineBakeTree record;
		record.id = tree.id;
		record.x = tree.x;
		record.z = tree.z;
		record.data = tree.data;
		sp.bakedTrees.push_back( record );
		spline_texelbounds( ix, iz, pBounds );
	}
}

static float spline_random( uint32_t a, uint32_t b, uint32_t c, uint32_t salt );

// a river's trees along its banks (Bank Trees): about Tree Spacing apart along each bank, each at random between Trees From
// and Trees To past the bed's edge, of its tree types and scale range; none in its water, on an earlier road's
// carriageway, nor once no tree slot is free. Each is kept, so taking the bake out hides it again
static void spline_planttrees( sSpline& sp, const std::vector<sRoadSample>& c, const std::unordered_set<uint32_t>& protectedTexels, float* pBounds )
{
	const sSplineRiver& v = sp.river;
	std::vector<uint32_t> types;
	for ( uint32_t t = 0; t < 64; t++ )
	{
		const uint32_t word = t < 32 ? v.plantTreeTypesLow : v.plantTreeTypesHigh;
		if ( word & (1u << (t & 31)) ) types.push_back( t );
	}
	const int n = (int)c.size();
	const float E = GGTerrain::GGTerrain_GetEditableSize();
	if ( types.empty() || n < 2 || v.plantTreeSpacing < 40.0f || E <= 0 ) return;
	const float halfW = v.bedWidth * 0.5f;
	const float length = c[ n - 1 ].s;
	const int scaleLow = std::min( v.plantTreeScaleLow, v.plantTreeScaleHigh ), scaleHigh = std::max( v.plantTreeScaleLow, v.plantTreeScaleHigh );
	auto toTexel = [E]( float x ) { return (x / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE; };
	for ( int side = -1; side <= 1; side += 2 )
	{
		const uint32_t salt = (uint32_t)(side + 1);
		int k = 0;
		float along = v.plantTreeSpacing * spline_random( sp.id, 7, 0, salt );
		for ( int count = 0; along < length && count < 4000; count++ )
		{
			while ( k < n - 2 && c[ k + 1 ].s < along ) k++;
			const float span = c[ k + 1 ].s - c[ k ].s;
			const float tt = span > 0 ? std::min( 1.0f, (along - c[ k ].s) / span ) : 0.0f;
			float tx = c[ k + 1 ].x - c[ k ].x, tz = c[ k + 1 ].z - c[ k ].z;
			const float len = sqrtf( tx * tx + tz * tz );
			if ( len > 0 ) { tx /= len; tz /= len; }
			const float out = halfW + v.plantTreeFrom + (v.plantTreeTo - v.plantTreeFrom) * spline_random( sp.id, 8, count, salt );
			const float x = c[ k ].x + (c[ k + 1 ].x - c[ k ].x) * tt - tz * out * side;
			const float z = c[ k ].z + (c[ k + 1 ].z - c[ k ].z) * tt + tx * out * side;
			along += v.plantTreeSpacing * (0.6f + 0.8f * spline_random( sp.id, 9, count, salt ));
			const int ix = (int)toTexel( x ), iz = (int)toTexel( z );
			if ( ix < 0 || iz < 0 || ix >= SPLINE_MAP_SIZE || iz >= SPLINE_MAP_SIZE ) continue;
			if ( protectedTexels.count( (uint32_t)iz * SPLINE_MAP_SIZE + (uint32_t)ix ) ) continue;
			// half a metre above the river's water there
			const float water = c[ k ].h + (c[ k + 1 ].h - c[ k ].h) * tt + v.waterDepth;
			float ground = water;
			if ( !GGTerrain::GGTerrain_GetHeight( x, z, &ground, 1, 1 ) || ground != ground || ground < water + 20.0f ) continue;
			const uint32_t type = types[ std::min( (size_t)(spline_random( sp.id, 10, count, salt ) * types.size()), types.size() - 1 ) ];
			const uint32_t scale = (uint32_t)(scaleLow + (scaleHigh - scaleLow) * spline_random( sp.id, 11, count, salt ));
			const int id = GGTrees::GGTrees_AddTree( x, z, type, scale );
			if ( id < 0 ) return;
			GGTrees::GGTreeSlot slot;
			if ( !GGTrees::GGTrees_GetTreeSlot( (uint32_t)id, &slot ) ) continue;
			sSplineBakeTree record;
			record.id = (uint32_t)id;
			record.x = slot.x;
			record.z = slot.z;
			record.data = slot.data;
			sp.plantedTrees.push_back( record );
			spline_texelbounds( ix, iz, pBounds );
		}
	}
}

// keeps the centre line as baked on the spline: the surface along it and the pavement's flat at each sample, for the kerb
// pass (spline_bakekerbs)
static void spline_bakeline( sSpline& sp, const std::vector<sRoadSample>& c, const sSplineShape& shape )
{
	sp.bakedLine.resize( c.size() );
	for ( size_t i = 0; i < c.size(); i++ )
	{
		sSplineBakeSample& b = sp.bakedLine[i];
		b.x = c[i].x;
		b.z = c[i].z;
		b.h = c[i].h;
		b.pad = shape.pPadLeft && shape.pPadRight ? std::max( (*shape.pPadLeft)[i], (*shape.pPadRight)[i] ) : std::max( shape.padLeft, shape.padRight );
	}
	sp.bakedHalfCore = shape.halfCore;
	sp.bakedTreeMargin = shape.treeMargin;
}

// the centre line of a spline baked before the level was loaded (its bake is saved, its line is not): the line again from
// its nodes, with the road's pavement flat and the settings as they are, until its next bake keeps the real thing
static void spline_ensureline( sSpline& sp )
{
	if ( !sp.bakedLine.empty() || sp.baked.empty() ) return;
	const float E = GGTerrain::GGTerrain_GetEditableSize();
	if ( E <= 0 ) return;
	std::vector<sRoadSample> c;
	std::vector<int> nodeSample;
	if ( !spline_centreline( sp, E * 2.0f / SPLINE_MAP_SIZE * 0.25f, c, nodeSample ) ) return;
	sSplineShape shape;
	if ( sp.kind == SPLINE_KIND_ROAD )
	{
		shape.halfCore = sp.road.width * 0.5f;
		shape.treeMargin = sp.road.treeMargin;
		if ( spline_pavesides( sp ) ) shape.padLeft = shape.padRight = std::max( 0.0f, sp.road.paveWidth - sp.road.paveInset ) + 20.0f;
	}
	else if ( sp.kind == SPLINE_KIND_RIVER )
	{
		shape.halfCore = sp.river.bedWidth * 0.5f;
		shape.treeMargin = sp.river.treeMargin;
	}
	else return;
	spline_bakeline( sp, c, shape );
}

// the texels a spline's bake records cover, found again when their count has changed
static void spline_bakedbounds( sSpline& s )
{
	if ( s.bakedBoundsFor == s.baked.size() ) return;
	s.bakedBounds[0] = s.bakedBounds[1] = SPLINE_MAP_SIZE;
	s.bakedBounds[2] = s.bakedBounds[3] = -1;
	for ( const sSplineBakeTexel& b : s.baked )
	{
		s.bakedBounds[0] = std::min( s.bakedBounds[0], (int)b.x );
		s.bakedBounds[1] = std::min( s.bakedBounds[1], (int)b.z );
		s.bakedBounds[2] = std::max( s.bakedBounds[2], (int)b.x );
		s.bakedBounds[3] = std::max( s.bakedBounds[3], (int)b.z );
	}
	s.bakedBoundsFor = s.baked.size();
}

// the ground averaged over a disc round a point, each texel in it once: a pin that one bump or the ground's noise can't
// move, and on an even slope the height at the point itself (so a road's end still meets sloping ground)
static float spline_groundfootprint( float x, float z, float radius )
{
	const float E = GGTerrain::GGTerrain_GetEditableSize();
	const float texel = E * 2.0f / SPLINE_MAP_SIZE;
	const int steps = texel > 0 ? std::max( 1, std::min( 64, (int)(radius / texel) ) ) : 1;
	double sum = 0;
	int count = 0;
	for ( int j = -steps; j <= steps; j++ )
	{
		for ( int i = -steps; i <= steps; i++ )
		{
			if ( i * i + j * j > steps * steps ) continue;
			const float px = x + i * texel, pz = z + j * texel;
			float h = 0;
			if ( !GGTerrain::GGTerrain_GetHeight( px, pz, &h, 1, 1 ) || h != h ) h = spline_groundy( px, pz );
			sum += h;
			count++;
		}
	}
	return count ? (float)(sum / count) : spline_groundy( x, z );
}

// a road's surface as baked at a point on its centre line (the nearest point of its line), false off it
static bool spline_bakedheightat( const sSpline& o, float x, float z, float* pH )
{
	if ( o.bakedLine.size() < 2 ) return false;
	float best = FLT_MAX, h = 0;
	for ( size_t i = 1; i < o.bakedLine.size(); i++ )
	{
		const sSplineBakeSample& a = o.bakedLine[ i - 1 ];
		const sSplineBakeSample& b = o.bakedLine[ i ];
		const float dx = b.x - a.x, dz = b.z - a.z, len2 = dx * dx + dz * dz;
		float t = len2 > 0 ? ((x - a.x) * dx + (z - a.z) * dz) / len2 : 0.0f;
		t = std::min( 1.0f, std::max( 0.0f, t ) );
		const float px = a.x + dx * t, pz = a.z + dz * t;
		const float d = (px - x) * (px - x) + (pz - z) * (pz - z);
		if ( d < best ) { best = d; h = a.h + (b.h - a.h) * t; }
	}
	if ( best > 100.0f * 100.0f ) return false;
	*pH = h;
	return true;
}

// TEMPORARY (2026-11-03): one engine log line per pin (road, sample, raw ground, smoothed, value used, why), while the
// junction pins are checked against the asset session's repro; 0 to silence, then remove
#define SPLINE_PIN_TRACE 1
static int g_iSplineBakePass = 0;

// a road: the ground averaged, pinned at its open ends and junctions, held to the maximum grade; flat across the
// carriageway with an optional crown. A pin is never one raw sample of the ground (an earlier road's bump, the ground's
// noise there, carried along the road by the pin and baked in, sampled again by the next bake: roads rising at junctions
// on flat ground, a little more each bake). In order: a junction's held height (Hold Height on any of its nodes), a node's
// held height, at a junction a road baked before it this pass (its surface there, so it meets it exactly), else the
// ground averaged round the point
static void spline_bakeroad( sSpline& sp, std::unordered_set<uint32_t>& protectedTexels, float* pBounds )
{
	const sSplineRoad& r = sp.road;
	const float E = GGTerrain::GGTerrain_GetEditableSize();
	if ( E <= 0 || r.width <= 0 ) return;
	std::vector<sRoadSample> c;
	std::vector<int> nodeSample;
	if ( !spline_centreline( sp, E * 2.0f / SPLINE_MAP_SIZE * 0.25f, c, nodeSample ) ) return;
	const int n = (int)c.size();
	spline_smoothprofile( c, r.smoothing );
	// each pin's value and its rank (a higher one wins at the same sample)
	enum { PIN_GROUND = 1, PIN_ROAD = 2, PIN_HELD = 3, PIN_HELDJUNCTION = 4 };
	std::map<int, std::pair<int, float>> pinAt;
	auto pin = [&pinAt]( int k, int rank, float value )
	{
		auto it = pinAt.find( k );
		if ( it == pinAt.end() || rank > it->second.first ) pinAt[ k ] = std::make_pair( rank, value );
	};
	const float footprint = std::max( spline_carriage( r ) * 0.5f, E * 2.0f / SPLINE_MAP_SIZE * 2.0f );
	if ( !(sp.closed && sp.nodes.size() > 2) )
	{
		pin( 0, PIN_GROUND, spline_groundfootprint( c[0].x, c[0].z, footprint ) );
		pin( n - 1, PIN_GROUND, spline_groundfootprint( c[ n - 1 ].x, c[ n - 1 ].z, footprint ) );
	}
	for ( size_t ni = 0; ni < sp.nodes.size(); ni++ )
	{
		const sSplineNode& node = sp.nodes[ ni ];
		const int k = nodeSample[ ni ];
		if ( k < 0 ) continue;
		float held = 0;
		if ( node.junction )
		{
			if ( spline_junctionheld( node.junction, &held ) ) { pin( k, PIN_HELDJUNCTION, held ); continue; }
			// another road at this junction baked this pass: its surface there
			bool bMet = false;
			for ( const sSpline& o : g_Splines )
			{
				if ( &o == &sp || o.kind != SPLINE_KIND_ROAD || o.bakedPass != g_iSplineBakePass ) continue;
				bool bJoined = false;
				for ( const sSplineNode& on : o.nodes ) if ( on.junction == node.junction ) { bJoined = true; break; }
				float h = 0;
				if ( bJoined && spline_bakedheightat( o, c[ k ].x, c[ k ].z, &h ) ) { pin( k, PIN_ROAD, h ); bMet = true; break; }
			}
			if ( !bMet ) pin( k, PIN_GROUND, spline_groundfootprint( c[ k ].x, c[ k ].z, footprint ) );
		}
		else if ( node.flags & SPLINE_NODE_HOLDHEIGHT )
		{
			// the road is built up or cut down to it, an end held there rather than at the ground, and the bake sculpts
			// the terrain to meet the road
			pin( k, PIN_HELD, node.y );
		}
	}
	std::vector<std::pair<int, float>> pins;
	for ( const auto& it : pinAt )
	{
		pins.push_back( std::make_pair( it.first, it.second.second ) );
		#if SPLINE_PIN_TRACE
		char trace[ 400 ];
		static const char* why[] = { "", "ground averaged", "road baked there", "held node", "held junction" };
		_snprintf_s( trace, sizeof(trace), _TRUNCATE, "spline pin: road %d '%s' sample %d of %d at (%.1f, %.1f): raw ground %.2f, smoothed %.2f, used %.2f (%s)",
			sp.id, sp.name, it.first, n, c[ it.first ].x, c[ it.first ].z, c[ it.first ].ground, c[ it.first ].h, it.second.second, why[ it.second.first ] );
		timestampactivity( 0, trace );
		#endif
	}
	// a held pin keeps the linear ramp to its neighbours; the others correct the road only near them
	std::vector<char> held( n, 0 );
	for ( const auto& it : pinAt ) if ( it.second.first == PIN_HELD || it.second.first == PIN_HELDJUNCTION ) held[ it.first ] = 1;
	std::vector<char> pinned;
	spline_pinprofile( c, pins, pinned, std::max( 0.0f, r.smoothing ), &held );

	// no steeper than the maximum grade, both ways, pins kept. Between two pins further apart in height than the grade
	// climbs over the length between them (a road joined to another at a junction the grade can't reach from its next
	// pin), as steep as they need, evenly: the grade pass could meet neither, and left the road stepped by the difference
	// at one of them (Quoc Lo 1A, 2026-11-22: joined to the ring road 134 m from its junction with Kim Ma, 9.4 m higher
	// than its 6% allows, a 1.3 m drop at the Kim Ma junction and a bump at the join)
	const float grade = std::max( 0.001f, r.maxGrade / 100.0f );
	std::vector<float> stepGrade( n, grade ); // the grade allowed from the sample before
	if ( g_bSplineGradeFix )
	{
		int last = -1;
		for ( int i = 0; i < n; i++ )
		{
			if ( !pinned[i] ) continue;
			if ( last >= 0 && i > last + 1 && c[i].s > c[ last ].s )
			{
				const float need = fabsf( c[i].h - c[ last ].h ) / (c[i].s - c[ last ].s) * 1.001f;
				if ( need > grade )
				{
					for ( int k = last + 1; k <= i; k++ ) stepGrade[k] = need;
					char trace[ 300 ];
					_snprintf_s( trace, sizeof(trace), _TRUNCATE, "spline grade: road %d '%s' climbs %.1f%% between samples %d and %d (%.0f m, its pins %.0f apart), past its Max Grade %.1f%%",
						sp.id, sp.name, need * 100.0f, last, i, (c[i].s - c[ last ].s) / SPLINE_UNITS_PER_M, fabsf( c[i].h - c[ last ].h ), r.maxGrade );
					timestampactivity( 0, trace );
				}
			}
			last = i;
		}
	}
	for ( int pass = 0; pass < 2; pass++ )
	{
		for ( int i = 1; i < n; i++ )
		{
			if ( pinned[i] ) continue;
			const float rise = stepGrade[i] * (c[i].s - c[i-1].s);
			c[i].h = std::min( std::max( c[i].h, c[i-1].h - rise ), c[i-1].h + rise );
		}
		for ( int i = n - 2; i >= 0; i-- )
		{
			if ( pinned[i] ) continue;
			const float rise = stepGrade[ i + 1 ] * (c[i+1].s - c[i].s);
			c[i].h = std::min( std::max( c[i].h, c[i+1].h - rise ), c[i+1].h + rise );
		}
	}

	// a closed road's line comes back to where it began: what its two ends differ by (the smoothing and the grade passes take
	// it as a line with two ends) is spread round it, so it has no step there (a Paved Area's rim stepped at its first node)
	if ( sp.closed && sp.nodes.size() > 2 && n > 2 && c[ n - 1 ].s > 0 )
	{
		const float h0 = c[0].h, h1 = c[ n - 1 ].h, mid = (h0 + h1) * 0.5f;
		for ( int i = 0; i < n; i++ )
		{
			const float f = c[i].s / c[ n - 1 ].s;
			c[i].h += (mid - h0) * (1.0f - f) + (mid - h1) * f;
		}
	}

	sSplineShape shape;
	shape.halfCore = spline_carriage( r ) * 0.5f;
	shape.edge = r.shoulder; // with no carriageway too: the kerb's open side meets the ground at the road's level, blended out
	shape.crown = r.crown;
	shape.coreMaterial = r.material;
	shape.edgeMaterial = r.carriageway ? r.edgeMaterial : 0;
	shape.grassMargin = r.grassMargin;
	shape.treeMargin = r.treeMargin;
	// under a pavement the ground is flat from the carriageway's edge to half a metre past it (a texel is about 2 m, so its
	// back never rises into it), each segment's sides
	std::vector<float> padLeft, padRight;
	if ( spline_pavesides( sp ) )
	{
		const float pad = std::max( 0.0f, r.paveWidth - r.paveInset ) + 20.0f;
		padLeft.assign( n, 0.0f );
		padRight.assign( n, 0.0f );
		const int segs = spline_segments( sp );
		for ( int seg = 0; seg < segs; seg++ )
		{
			const int sides = spline_segpave( sp, seg );
			const int k0 = std::max( 0, nodeSample[ seg ] );
			const int k1 = seg + 1 < segs ? nodeSample[ seg + 1 ] : n;
			for ( int k = k0; k < std::min( n, k1 ); k++ )
			{
				if ( sides & SPLINE_PAVE_LEFT ) padLeft[k] = pad;
				if ( sides & SPLINE_PAVE_RIGHT ) padRight[k] = pad;
			}
			if ( sides & SPLINE_PAVE_LEFT ) shape.padLeft = pad;
			if ( sides & SPLINE_PAVE_RIGHT ) shape.padRight = pad;
		}
		if ( n > 1 ) { padLeft[ n - 1 ] = padLeft[ n - 2 ]; padRight[ n - 1 ] = padRight[ n - 2 ]; }
		shape.pPadLeft = &padLeft;
		shape.pPadRight = &padRight;
	}
	spline_bakeline( sp, c, shape );
	spline_bakeshape( sp, c, shape, protectedTexels, pBounds );
}

// a river: the ground averaged and lowered by the depth, never rising from the first node to the last when downhill;
// pinned at a junction with an earlier river (its bed there), so a tributary meets it; a flat bed, banks up to the ground
static void spline_bakeriver( int si, std::unordered_set<uint32_t>& protectedTexels, float* pBounds )
{
	sSpline& sp = g_Splines[ si ];
	const sSplineRiver& v = sp.river;
	const float E = GGTerrain::GGTerrain_GetEditableSize();
	if ( E <= 0 || v.bedWidth <= 0 ) return;
	std::vector<sRoadSample> c;
	std::vector<int> nodeSample;
	if ( !spline_centreline( sp, E * 2.0f / SPLINE_MAP_SIZE * 0.25f, c, nodeSample ) ) return;
	const int n = (int)c.size();
	spline_smoothprofile( c, v.smoothing );
	for ( sRoadSample& p : c ) p.h -= v.depth;
	std::vector<std::pair<int, float>> pins;
	for ( size_t ni = 0; ni < sp.nodes.size(); ni++ )
	{
		const int junction = sp.nodes[ ni ].junction;
		if ( !junction || nodeSample[ ni ] < 0 ) continue;
		bool bEarlierRiver = false;
		for ( int sj = 0; sj < si && !bEarlierRiver; sj++ )
		{
			if ( g_Splines[ sj ].kind != SPLINE_KIND_RIVER ) continue;
			for ( const sSplineNode& other : g_Splines[ sj ].nodes ) if ( other.junction == junction ) { bEarlierRiver = true; break; }
		}
		if ( bEarlierRiver ) pins.push_back( { nodeSample[ ni ], c[ nodeSample[ ni ] ].ground } );
	}
	std::vector<char> pinned;
	spline_pinprofile( c, pins, pinned );
	if ( v.downhill )
	{
		for ( int i = 1; i < n; i++ ) if ( !pinned[i] ) c[i].h = std::min( c[i].h, c[i-1].h );
	}

	// how much of the bed is below the level's water line (only that part holds water)
	int wet = 0;
	for ( const sRoadSample& p : c ) if ( p.h < t.terrain.waterliney_f ) wet++;
	sp.wetFraction = (float)wet / (float)n;

	sSplineShape shape;
	shape.halfCore = v.bedWidth * 0.5f;
	shape.edge = v.banks;
	if ( v.raiseBanks && v.waterDepth > 0 ) shape.crest = v.waterDepth + 40.0f; // a metre above the water
	shape.coreMaterial = v.bedMaterial;
	shape.edgeMaterial = v.bankMaterial;
	shape.grassMargin = v.grassMargin;
	shape.treeMargin = v.treeMargin;
	shape.plantGrass = v.plantGrass;
	shape.plantFrom = v.plantGrassFrom;
	shape.plantTo = std::max( v.plantGrassFrom, v.plantGrassTo );
	shape.plantCover = v.plantGrassCover;
	spline_bakeline( sp, c, shape );
	spline_bakeshape( sp, c, shape, protectedTexels, pBounds );
	spline_planttrees( sp, c, protectedTexels, pBounds );
}

// makes the terrain, grass and trees show the changes inside the bounds
static void spline_refresh( const float* pBounds )
{
	if ( pBounds[0] > pBounds[2] ) return;
	const float margin = GGTerrain::GGTerrain_GetEditableSize() * 4.0f / SPLINE_MAP_SIZE;
	GGTerrain::GGTerrain_InvalidateRegion( pBounds[0] - margin, pBounds[1] - margin, pBounds[2] + margin, pBounds[3] + margin, GGTERRAIN_INVALIDATE_ALL );
	GGTerrain::GGTerrain_MaterialMapChanged( pBounds[0] - margin, pBounds[1] - margin, pBounds[2] + margin, pBounds[3] + margin );
	GGGrass::GGGrass_UpdateInstances();
	GGTrees::GGTrees_RefreshRect( pBounds[0] - margin, pBounds[1] - margin, pBounds[2] + margin, pBounds[3] + margin );
	g.projectmodified = 1;
}

// the splines joined to the given ones, through their junctions
static void spline_joined( std::vector<char>& in )
{
	bool bGrew = true;
	while ( bGrew )
	{
		bGrew = false;
		std::unordered_set<int> junctions;
		for ( size_t si = 0; si < g_Splines.size(); si++ )
			if ( in[ si ] ) for ( const sSplineNode& node : g_Splines[ si ].nodes ) if ( node.junction ) junctions.insert( node.junction );
		for ( size_t si = 0; si < g_Splines.size(); si++ )
		{
			if ( in[ si ] ) continue;
			for ( const sSplineNode& node : g_Splines[ si ].nodes )
			{
				if ( node.junction && junctions.count( node.junction ) ) { in[ si ] = 1; bGrew = true; break; }
			}
		}
	}
}

// restores the splines in the group (last first) and bakes the roads among them (in list order)
static void spline_bakekerbs( const std::vector<char>& in, std::unordered_set<uint32_t>& protectedTexels, float* pBounds );

static void spline_bakefills( const std::vector<char>& in, std::unordered_set<uint32_t>& protectedTexels, float* pBounds );

static void spline_bakegroup( const std::vector<char>& in )
{
	float bounds[4] = { FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX };
	for ( int si = (int)g_Splines.size() - 1; si >= 0; si-- ) if ( in[ si ] ) spline_restore( g_Splines[ si ], bounds );

	// the other roads' carriageways, where their bake is still there, keep their surface
	float* pH = GGTerrain::GGTerrain_GetHeightEditMap();
	std::unordered_set<uint32_t> protectedTexels;
	for ( size_t si = 0; si < g_Splines.size(); si++ )
	{
		if ( in[ si ] ) continue;
		for ( const sSplineBakeTexel& b : g_Splines[ si ].baked )
		{
			if ( !(b.flags & SPLINE_TEXEL_CARRIAGEWAY) || !pH ) continue;
			if ( pH[ (SPLINE_MAP_SIZE - 1 - b.z) * SPLINE_MAP_SIZE + b.x ] == b.heightAfter ) protectedTexels.insert( (uint32_t)b.z * SPLINE_MAP_SIZE + b.x );
		}
	}

	// a road meets the surface of one baked before it this pass at a junction (spline_bakeroad), never one baked before
	g_iSplineBakePass++;
	for ( size_t si = 0; si < g_Splines.size(); si++ )
	{
		if ( !in[ si ] ) continue;
		sSpline& s = g_Splines[ si ];
		if ( s.kind == SPLINE_KIND_ROAD ) spline_bakeroad( s, protectedTexels, bounds );
		else if ( s.kind == SPLINE_KIND_RIVER ) spline_bakeriver( (int)si, protectedTexels, bounds );
		s.bakedSignature = spline_signature( s );
		s.bakeCount++;
		s.bakedPass = g_iSplineBakePass;
	}
	spline_bakekerbs( in, protectedTexels, bounds );
	spline_bakefills( in, protectedTexels, bounds );
	spline_refresh( bounds );
}

// restores one spline's bake now (before it is deleted or merged), and marks the splines joined to it to bake again
static void spline_unbake( int si )
{
	sSpline& s = g_Splines[ si ];
	if ( s.baked.empty() && s.bakedTrees.empty() ) return;
	float bounds[4] = { FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX };
	spline_restore( s, bounds );
	spline_refresh( bounds );
	std::vector<char> in( g_Splines.size(), 0 );
	in[ si ] = 1;
	spline_joined( in );
	for ( size_t sj = 0; sj < g_Splines.size(); sj++ ) if ( in[ sj ] && (int)sj != si ) g_Splines[ sj ].bakedSignature = 0;
	if ( s.kind == SPLINE_KIND_ROAD ) for ( sSpline& o : g_Splines ) if ( o.kind == SPLINE_KIND_FILL ) o.bakedSignature = 0; // GG: the fills round it
}

// bakes the splines that changed since their last bake (roads with Auto Apply, and Apply), with every spline joined to
// them; never while dragging or editing a value, nor while the terrain is regenerating
static void spline_bakechanged( void )
{
	if ( iDragNode >= 0 || ImGui::IsAnyItemActive() ) return;
	if ( ImGui::GetFrameCount() - g_iSplineLoadFrame < SPLINE_LOAD_SETTLE_FRAMES ) return;
	if ( !GGTerrain::GGTerrain_IsReady() ) return;
	const size_t count = g_Splines.size();
	std::vector<char> in( count, 0 );
	bool bAny = false;
	for ( size_t si = 0; si < count; si++ )
	{
		const sSpline& s = g_Splines[ si ];
		const bool bChanged = spline_signature( s ) != s.bakedSignature;
		bool bBake = false;
		const bool bForce = (int)si == iApplySpline || g_SplineForceBake.count( s.id ) != 0;
		if ( s.kind == SPLINE_KIND_ROAD ) bBake = (bChanged && s.road.autoApply) || bForce;
		else if ( s.kind == SPLINE_KIND_RIVER ) bBake = (bChanged && s.river.autoApply) || bForce;
		else if ( s.kind == SPLINE_KIND_FILL ) bBake = bChanged || bForce;
		else bBake = !s.baked.empty() || !s.bakedTrees.empty();
		if ( bBake ) { in[ si ] = 1; bAny = true; }
	}
	iApplySpline = -1;
	g_SplineForceBake.clear();
	if ( !bAny ) return;
	spline_joined( in );
	// a Fill Block is the roads' round it: restored before any road bakes and baked again after
	bool bRoad = false;
	for ( size_t si = 0; si < count; si++ ) if ( in[ si ] && g_Splines[ si ].kind == SPLINE_KIND_ROAD ) bRoad = true;
	if ( bRoad ) for ( size_t si = 0; si < count; si++ ) if ( g_Splines[ si ].kind == SPLINE_KIND_FILL ) in[ si ] = 1;
	spline_bakegroup( in );
}

//
// River water
//

static uint64_t spline_hashmix( uint64_t h, const void* p, size_t bytes )
{
	const uint8_t* b = (const uint8_t*)p;
	for ( size_t i = 0; i < bytes; i++ ) { h ^= b[i]; h *= 0x100000001b3ULL; }
	return h;
}

// the river's water look: the main water's colour, with its flow and waves relative to their defaults, or its own
static WickedCallWaterLook spline_waterlook( const sSplineRiver& v )
{
	WickedCallWaterLook look;
	if ( v.mainLook )
	{
		look.r = t.visuals.WaterRed_f / 255.0f;
		look.g = t.visuals.WaterGreen_f / 255.0f;
		look.b = t.visuals.WaterBlue_f / 255.0f;
		look.a = 0.8f;
		look.speed = std::min( 4.0f, std::max( 0.1f, t.visuals.WaterSpeed1 / 0.06f ) );
		look.distortion = std::min( 4.0f, std::max( 0.1f, t.visuals.fWaterWaveAmplitude / 20.0f ) );
		look.fogMin = t.visuals.WaterFogMinDist;
		look.fogMax = t.visuals.WaterFogMaxDist;
		look.fogMinAmount = t.visuals.WaterFogMinAmount;
		look.foam = v.foam;
	}
	else
	{
		look.r = v.colour[0]; look.g = v.colour[1]; look.b = v.colour[2];
		look.a = v.clarity;
		look.speed = v.flow;
		look.distortion = v.waves;
		look.foam = v.foam;
		look.uvScale = v.ripples > 0.01f ? 1.0f / v.ripples : 1.0f;
		look.fogMin = 0.0f;
		look.fogMax = v.seeDepth;
		look.fogMinAmount = 1.0f - v.clarity;
	}
	look.direction = 0.75f; // downstream, the surface's v rising (the shader's pattern moves against its direction)
	look.scroll = look.speed;
	return look;
}

static uint64_t spline_waterlookhash( const WickedCallWaterLook& look )
{
	return spline_hashmix( 0xcbf29ce484222325ULL, &look, sizeof(look) );
}

static void spline_rebuildwatermap( void )
{
	g_RiverWater.clear();
	for ( const sSpline& s : g_Splines )
	{
		for ( const auto& texel : s.waterTexels )
		{
			auto it = g_RiverWater.find( texel.first );
			if ( it == g_RiverWater.end() || texel.second.height > it->second.height ) g_RiverWater[ texel.first ] = texel.second;
		}
	}
}

// the river's water surface, a cross section a texel apart along the river:
// - its level the water depth above the baked bed, but no higher than the lower bank's crest (so the water never stands
//   over lower ground beside it), the dip eased along the river
// - each side reaching to where the terrain rises above the water, and a little further under the bank so its edge is
//   never seen
// - where it falls to the sea it meets the sea's surface and ends
// Its texture coordinates are in world units, so the ripples keep their size; and the texels under it are kept, with the
// water's height over each
static void spline_buildwater( sSpline& s )
{
	if ( s.waterEntity ) WickedCall_DeleteWaterSurface( s.waterEntity );
	s.waterEntity = 0;
	s.waterTexels.clear();
	s.waterLowered = 0.0f;
	if ( s.kind != SPLINE_KIND_RIVER || s.baked.empty() ) return;
	const sSplineRiver& v = s.river;
	const float E = GGTerrain::GGTerrain_GetEditableSize();
	if ( E <= 0 || v.waterDepth <= 0 ) return;
	const float texel = E * 2.0f / SPLINE_MAP_SIZE;
	std::vector<sRoadSample> c;
	std::vector<int> nodeSample;
	if ( !spline_centreline( s, texel, c, nodeSample ) ) return;
	const int n = (int)c.size();
	const float sea = t.terrain.waterliney_f;

	// each section's normal (left is -, right +) and the baked terrain out along each side
	const float step = texel * 0.5f;
	const float reach = v.bedWidth * 0.5f + v.banks + std::max( v.banks * 0.5f, texel * 2.0f );
	const int steps = std::max( 3, (int)(reach / step) + 2 );
	std::vector<float> nxs( n ), nzs( n ), sideH( (size_t)n * 2 * steps );
	std::vector<float> limit( n ), level( n );
	int lowered = 0;
	for ( int i = 0; i < n; i++ )
	{
		const sRoadSample& a = c[ std::max( 0, i - 1 ) ];
		const sRoadSample& b = c[ std::min( n - 1, i + 1 ) ];
		float tx = b.x - a.x, tz = b.z - a.z;
		const float len = sqrtf( tx * tx + tz * tz );
		if ( len > 0 ) { tx /= len; tz /= len; }
		nxs[i] = -tz;
		nzs[i] = tx;
		float crest[2] = { -FLT_MAX, -FLT_MAX };
		for ( int side = 0; side < 2; side++ )
		{
			const float sign = side == 0 ? -1.0f : 1.0f;
			float* h = &sideH[ ((size_t)i * 2 + side) * steps ];
			for ( int k = 0; k < steps; k++ )
			{
				const float px = c[i].x + sign * nxs[i] * k * step, pz = c[i].z + sign * nzs[i] * k * step;
				float y = 0;
				if ( !GGTerrain::GGTerrain_GetHeight( px, pz, &y, 1, 1 ) || y != y ) y = spline_groundy( px, pz );
				h[k] = y;
				crest[ side ] = std::max( crest[ side ], y );
			}
		}
		const float design = c[i].ground + v.waterDepth;
		limit[i] = std::min( design, std::min( crest[0], crest[1] ) - 10.0f );
		if ( limit[i] < design - 5.0f ) lowered++;
	}
	s.waterLowered = (float)lowered / (float)n;

	// how far a low bank lowers the water, eased over a few sections either side, never above any section's own limit;
	// the lowering is eased, not the level, which falls fast along a steep river
	const int window = 4;
	std::vector<float> lowering( n ), widened( n );
	for ( int i = 0; i < n; i++ ) lowering[i] = (c[i].ground + v.waterDepth) - limit[i];
	for ( int i = 0; i < n; i++ )
	{
		float m = lowering[i];
		for ( int j = std::max( 0, i - window ); j <= std::min( n - 1, i + window ); j++ ) m = std::max( m, lowering[j] );
		widened[i] = m;
	}
	for ( int i = 0; i < n; i++ )
	{
		float sum = 0;
		int count = 0;
		for ( int j = std::max( 0, i - window ); j <= std::min( n - 1, i + window ); j++ ) { sum += widened[j]; count++; }
		level[i] = std::min( c[i].ground + v.waterDepth - sum / count, limit[i] );
	}

	// the water's slope (downhill positive), its turbulence where the slope changes sharply (the lip and the foot of a steep
	// run) and a little along a steep run, eased out up and down stream; and how fast it runs, faster where it is steep
	// the slope is taken from the level smoothed over some 20 m, as the baked heights step a little from texel to texel, and
	// only a change of slope over 3% (or a slope over 12%) counts, so an even slope has none
	std::vector<float> grade( n ), turbulence( n ), speed( n ), smoothLevel( n );
	for ( int i = 0; i < n; i++ )
	{
		float sum = 0;
		int count = 0;
		for ( int j = std::max( 0, i - 6 ); j <= std::min( n - 1, i + 6 ); j++ ) { sum += level[j]; count++; }
		smoothLevel[i] = sum / count;
	}
	for ( int i = 0; i < n; i++ )
	{
		const int a = std::max( 0, i - 4 ), b = std::min( n - 1, i + 4 );
		grade[i] = c[b].s > c[a].s ? (smoothLevel[a] - smoothLevel[b]) / (c[b].s - c[a].s) : 0.0f;
	}
	{
		std::vector<float> raw( n ), widened( n );
		for ( int i = 0; i < n; i++ )
		{
			const float change = fabsf( grade[ std::min( n - 1, i + 4 ) ] - grade[ std::max( 0, i - 4 ) ] );
			const float bend = std::min( 1.0f, std::max( 0.0f, (change - 0.03f) / 0.10f ) );
			const float steep = std::min( 1.0f, std::max( 0.0f, (grade[i] - 0.12f) / 0.25f ) );
			raw[i] = std::min( 1.0f, v.rapids * (bend + 0.4f * steep) );
		}
		for ( int i = 0; i < n; i++ )
		{
			float m = raw[i];
			for ( int j = std::max( 0, i - 2 ); j <= std::min( n - 1, i + 2 ); j++ ) m = std::max( m, raw[j] );
			widened[i] = m;
		}
		for ( int i = 0; i < n; i++ )
		{
			float sum = 0, fastSum = 0;
			int count = 0;
			for ( int j = std::max( 0, i - 5 ); j <= std::min( n - 1, i + 5 ); j++ )
			{
				sum += widened[j];
				fastSum += 1.0f + v.steepFlow * std::min( 2.0f, std::max( 0.0f, grade[j] ) / 0.15f );
				count++;
			}
			turbulence[i] = std::min( 1.0f, sum / count );
			speed[i] = std::min( 6.0f, fastSum / count );
		}
	}

	// where a side's terrain rises to the level, and a little further while it stays above it
	auto edge = [&]( int i, int side, float L )
	{
		const float* h = &sideH[ ((size_t)i * 2 + side) * steps ];
		int k = 0;
		while ( k < steps && h[k] < L ) k++;
		if ( k >= steps ) return (steps - 1) * step;
		float dist = 0;
		if ( k > 0 ) dist = ((k - 1) + (L - h[k-1]) / std::max( 0.001f, h[k] - h[k-1] )) * step;
		const float under = texel * 0.6f;
		float out = dist + under;
		for ( int j = k + 1; j < steps && j * step <= dist + under; j++ )
		{
			if ( h[j] < L ) { out = std::max( dist, (j - 1) * step ); break; }
		}
		return std::min( out, (steps - 1) * step );
	};

	// the sections with water, those below the sea, and the strip between wet sections not both below the sea
	std::vector<char> wet( n ), below( n );
	for ( int i = 0; i < n; i++ )
	{
		wet[i] = level[i] > c[i].ground + 15.0f;
		below[i] = level[i] <= sea + 2.0f;
	}
	// the rapids fade out over 40 m before the river meets the sea (no rapids run into it), and before its last node with
	// Calm River End
	{
		float nextSea = FLT_MAX;
		for ( int i = n - 1; i >= 0; i-- )
		{
			if ( below[i] ) nextSea = c[i].s;
			float calm = nextSea < FLT_MAX ? std::min( 1.0f, std::max( 0.0f, (nextSea - c[i].s) / 1575.0f ) ) : 1.0f;
			if ( v.calmEnd ) calm *= std::min( 1.0f, std::max( 0.0f, (c[ n - 1 ].s - c[i].s) / 1575.0f ) );
			turbulence[i] *= calm;
		}
	}
	const float tile = 600.0f;
	std::vector<float> positions, uvs, uvs2;
	std::vector<uint32_t> indices;
	std::vector<int> vertex( n, -1 );
	std::vector<float> drawLevel( n ), leftEdge( n ), rightEdge( n );
	auto addSection = [&]( int i )
	{
		if ( vertex[i] >= 0 ) return;
		drawLevel[i] = below[i] ? sea + 1.0f : level[i];
		leftEdge[i] = edge( i, 0, drawLevel[i] );
		rightEdge[i] = edge( i, 1, drawLevel[i] );
		vertex[i] = (int)(positions.size() / 3);
		const float left[3] = { c[i].x - nxs[i] * leftEdge[i], drawLevel[i], c[i].z - nzs[i] * leftEdge[i] };
		const float right[3] = { c[i].x + nxs[i] * rightEdge[i], drawLevel[i], c[i].z + nzs[i] * rightEdge[i] };
		positions.insert( positions.end(), left, left + 3 );
		positions.insert( positions.end(), right, right + 3 );
		const float uvLeft[2] = { -leftEdge[i] / tile, c[i].s / tile }, uvRight[2] = { rightEdge[i] / tile, c[i].s / tile };
		uvs.insert( uvs.end(), uvLeft, uvLeft + 2 );
		uvs.insert( uvs.end(), uvRight, uvRight + 2 );
		const float rough[4] = { turbulence[i], speed[i], turbulence[i], speed[i] };
		uvs2.insert( uvs2.end(), rough, rough + 4 );
	};
	std::vector<int> quads;
	for ( int i = 1; i < n; i++ )
	{
		if ( !wet[ i - 1 ] || !wet[i] || (below[ i - 1 ] && below[i]) ) continue;
		addSection( i - 1 );
		addSection( i );
		const uint32_t a0 = (uint32_t)vertex[ i - 1 ], b0 = (uint32_t)vertex[i];
		const uint32_t quad[6] = { a0, b0, a0 + 1, a0 + 1, b0, b0 + 1 };
		indices.insert( indices.end(), quad, quad + 6 );
		quads.push_back( i );
	}
	if ( indices.empty() ) return;
	const WickedCallWaterLook look = spline_waterlook( v );
	s.waterEntity = WickedCall_CreateWaterSurface( positions.data(), uvs.data(), (uint32_t)(positions.size() / 3), indices.data(), (uint32_t)indices.size(), look, uvs2.data() );
	s.waterLook = spline_waterlookhash( look );

	// the texels under the water, and its height, turbulence and current over each (the shader's flow: 0.03 texture tiles
	// a second at speed 1, a tile 600 units over its UV scale)
	const float baseFlow = 0.03f * look.speed * tile / std::max( 0.01f, look.uvScale );
	std::unordered_map<uint32_t, sRiverTexel> under;
	auto toTexel = [E]( float x ) { return (x / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE; };
	for ( int i : quads )
	{
		const int ia = i - 1, ib = i;
		const sRoadSample& a = c[ ia ];
		const sRoadSample& b = c[ ib ];
		const float wide = std::max( std::max( leftEdge[ia], rightEdge[ia] ), std::max( leftEdge[ib], rightEdge[ib] ) );
		const int ix0 = std::max( 0, (int)floorf( toTexel( std::min( a.x, b.x ) - wide ) ) ), ix1 = std::min( SPLINE_MAP_SIZE - 1, (int)ceilf( toTexel( std::max( a.x, b.x ) + wide ) ) );
		const int iz0 = std::max( 0, (int)floorf( toTexel( std::min( a.z, b.z ) - wide ) ) ), iz1 = std::min( SPLINE_MAP_SIZE - 1, (int)ceilf( toTexel( std::max( a.z, b.z ) + wide ) ) );
		const float dx = b.x - a.x, dz = b.z - a.z;
		const float len2 = dx * dx + dz * dz;
		const float nx = (nxs[ia] + nxs[ib]) * 0.5f, nz = (nzs[ia] + nzs[ib]) * 0.5f;
		for ( int iz = iz0; iz <= iz1; iz++ )
		{
			const float wz = ((float)iz / SPLINE_MAP_SIZE * 2.0f - 1.0f) * E;
			for ( int ix = ix0; ix <= ix1; ix++ )
			{
				const float wx = ((float)ix / SPLINE_MAP_SIZE * 2.0f - 1.0f) * E;
				float tt = len2 > 0 ? ((wx - a.x) * dx + (wz - a.z) * dz) / len2 : 0;
				if ( tt < -0.01f || tt > 1.01f ) continue;
				tt = std::min( 1.0f, std::max( 0.0f, tt ) );
				const float lateral = (wx - (a.x + dx * tt)) * nx + (wz - (a.z + dz * tt)) * nz;
				const float leftLimit = leftEdge[ia] + (leftEdge[ib] - leftEdge[ia]) * tt;
				const float rightLimit = rightEdge[ia] + (rightEdge[ib] - rightEdge[ia]) * tt;
				if ( lateral < -leftLimit || lateral > rightLimit ) continue;
				const uint32_t key = (uint32_t)iz * SPLINE_MAP_SIZE + (uint32_t)ix;
				sRiverTexel texel;
				texel.height = drawLevel[ia] + (drawLevel[ib] - drawLevel[ia]) * tt;
				texel.turbulence = turbulence[ia] + (turbulence[ib] - turbulence[ia]) * tt;
				texel.wade = s.river.wadeDepth;
				const float flow = baseFlow * (speed[ia] + (speed[ib] - speed[ia]) * tt);
				texel.flowX = (nzs[ia] + (nzs[ib] - nzs[ia]) * tt) * flow; // downstream is the normal turned back a quarter
				texel.flowZ = -(nxs[ia] + (nxs[ib] - nxs[ia]) * tt) * flow;
				auto it = under.find( key );
				if ( it == under.end() || texel.height > it->second.height ) under[ key ] = texel;
			}
		}
	}
	s.waterTexels.assign( under.begin(), under.end() );
}

// what a river's water surface is built from: its bake and its water depth
static uint64_t spline_watershape( const sSpline& s )
{
	if ( s.kind != SPLINE_KIND_RIVER || s.baked.empty() ) return 0;
	uint64_t h = spline_hashmix( 0xcbf29ce484222325ULL, &s.bakedSignature, sizeof(s.bakedSignature) );
	h = spline_hashmix( h, &s.bakeCount, sizeof(s.bakeCount) );
	h = spline_hashmix( h, &s.river.waterDepth, sizeof(s.river.waterDepth) );
	h = spline_hashmix( h, &s.river.rapids, sizeof(s.river.rapids) );
	h = spline_hashmix( h, &s.river.steepFlow, sizeof(s.river.steepFlow) );
	h = spline_hashmix( h, &s.river.calmEnd, sizeof(s.river.calmEnd) );
	h = spline_hashmix( h, &s.river.wadeDepth, sizeof(s.river.wadeDepth) );
	const WickedCallWaterLook look = spline_waterlook( s.river );
	h = spline_hashmix( h, &look.speed, sizeof(look.speed) );
	h = spline_hashmix( h, &look.uvScale, sizeof(look.uvScale) );
	h = spline_hashmix( h, &t.terrain.waterliney_f, sizeof(t.terrain.waterliney_f) );
	return h ? h : 1;
}

// builds the rivers' water surfaces that changed (their bake or water depth), once the terrain is ready (or now when
// forced), and gives a changed look to the rest; called every frame in the editor and in game
void spline_updatewater( bool bForce )
{
	if ( g_iSplineWaterWait > 0 ) g_iSplineWaterWait--;
	const bool bCanBuild = bForce || (g_iSplineWaterWait == 0 && GGTerrain::GGTerrain_IsReady());
	bool bMapChanged = false;
	for ( sSpline& s : g_Splines )
	{
		const uint64_t shape = spline_watershape( s );
		if ( shape != s.waterShape )
		{
			if ( !bCanBuild ) continue;
			spline_buildwater( s );
			s.waterShape = shape;
			bMapChanged = true;
			continue;
		}
		if ( s.waterEntity )
		{
			const WickedCallWaterLook look = spline_waterlook( s.river );
			const uint64_t lookHash = spline_waterlookhash( look );
			if ( lookHash != s.waterLook )
			{
				WickedCall_SetWaterSurfaceLook( s.waterEntity, look );
				s.waterLook = lookHash;
			}
		}
	}
	if ( bMapChanged ) spline_rebuildwatermap();
}

// the water's height at a point: a river's where one flows over it, else the level's water line
float spline_waterheightat( float x, float z, int* pIsRiver )
{
	if ( pIsRiver ) *pIsRiver = 0;
	float h = t.terrain.waterliney_f;
	const float E = GGTerrain::GGTerrain_GetEditableSize();
	if ( g_RiverWater.empty() || E <= 0 ) return h;
	const int ix = (int)((x / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE + 0.5f), iz = (int)((z / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE + 0.5f);
	if ( ix < 0 || iz < 0 || ix >= SPLINE_MAP_SIZE || iz >= SPLINE_MAP_SIZE ) return h;
	auto it = g_RiverWater.find( (uint32_t)iz * SPLINE_MAP_SIZE + (uint32_t)ix );
	if ( it != g_RiverWater.end() && it->second.height > h )
	{
		h = it->second.height;
		if ( pIsRiver ) *pIsRiver = 1;
	}
	return h;
}

// the current of a river's water at a point (units a second, downstream), 0 where no river flows above the sea
void spline_waterflowat( float x, float z, float* pFlowX, float* pFlowZ )
{
	*pFlowX = *pFlowZ = 0.0f;
	const float E = GGTerrain::GGTerrain_GetEditableSize();
	if ( g_RiverWater.empty() || E <= 0 ) return;
	const int ix = (int)((x / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE + 0.5f), iz = (int)((z / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE + 0.5f);
	if ( ix < 0 || iz < 0 || ix >= SPLINE_MAP_SIZE || iz >= SPLINE_MAP_SIZE ) return;
	auto it = g_RiverWater.find( (uint32_t)iz * SPLINE_MAP_SIZE + (uint32_t)ix );
	if ( it == g_RiverWater.end() || it->second.height <= t.terrain.waterliney_f ) return;
	*pFlowX = it->second.flowX;
	*pFlowZ = it->second.flowZ;
}

// how turbulent a river's water is at a point, 0 (smooth, or no river above the sea there) to 1 (rapids)
float spline_riverturbulenceat( float x, float z )
{
	const float E = GGTerrain::GGTerrain_GetEditableSize();
	if ( g_RiverWater.empty() || E <= 0 ) return 0.0f;
	const int ix = (int)((x / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE + 0.5f), iz = (int)((z / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE + 0.5f);
	if ( ix < 0 || iz < 0 || ix >= SPLINE_MAP_SIZE || iz >= SPLINE_MAP_SIZE ) return 0.0f;
	auto it = g_RiverWater.find( (uint32_t)iz * SPLINE_MAP_SIZE + (uint32_t)ix );
	if ( it == g_RiverWater.end() || it->second.height <= t.terrain.waterliney_f ) return 0.0f;
	return it->second.turbulence;
}

// for the navmesh bake: the level under the rivers' water above which the ground is walkable at a point, the water's height
// less the river's wade depth (none: -1e30), and a hash of those levels over a rect (0 none)
float spline_riverwaterlevel( float x, float z )
{
	const float E = GGTerrain::GGTerrain_GetEditableSize();
	if ( g_RiverWater.empty() || E <= 0 ) return -1e30f;
	const int ix = (int)((x / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE + 0.5f), iz = (int)((z / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE + 0.5f);
	if ( ix < 0 || iz < 0 || ix >= SPLINE_MAP_SIZE || iz >= SPLINE_MAP_SIZE ) return -1e30f;
	auto it = g_RiverWater.find( (uint32_t)iz * SPLINE_MAP_SIZE + (uint32_t)ix );
	return it != g_RiverWater.end() ? it->second.height - it->second.wade : -1e30f;
}

uint64_t spline_riverwaterinputs( float minX, float minZ, float maxX, float maxZ )
{
	const float E = GGTerrain::GGTerrain_GetEditableSize();
	if ( g_RiverWater.empty() || E <= 0 ) return 0;
	const int ix0 = std::max( 0, (int)floorf( (minX / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE ) ), ix1 = std::min( SPLINE_MAP_SIZE - 1, (int)ceilf( (maxX / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE ) );
	const int iz0 = std::max( 0, (int)floorf( (minZ / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE ) ), iz1 = std::min( SPLINE_MAP_SIZE - 1, (int)ceilf( (maxZ / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE ) );
	uint64_t h = 0xcbf29ce484222325ULL;
	bool bAny = false;
	if ( (uint64_t)(ix1 - ix0 + 1) * (uint64_t)(iz1 - iz0 + 1) > g_RiverWater.size() * 4 )
	{
		// a large rect (the whole map): every river texel, in key order so the hash doesn't depend on the map's order
		std::vector<std::pair<uint32_t, float>> all;
		all.reserve( g_RiverWater.size() );
		for ( const auto& texel : g_RiverWater ) all.push_back( { texel.first, texel.second.height - texel.second.wade } );
		std::sort( all.begin(), all.end() );
		for ( const auto& texel : all )
		{
			const int ix = (int)(texel.first % SPLINE_MAP_SIZE), iz = (int)(texel.first / SPLINE_MAP_SIZE);
			if ( ix < ix0 || ix > ix1 || iz < iz0 || iz > iz1 ) continue;
			h = spline_hashmix( h, &texel.first, sizeof(texel.first) );
			h = spline_hashmix( h, &texel.second, sizeof(texel.second) );
			bAny = true;
		}
	}
	else
	{
		for ( int iz = iz0; iz <= iz1; iz++ )
		{
			for ( int ix = ix0; ix <= ix1; ix++ )
			{
				const uint32_t key = (uint32_t)iz * SPLINE_MAP_SIZE + (uint32_t)ix;
				auto it = g_RiverWater.find( key );
				if ( it == g_RiverWater.end() ) continue;
				const float level = it->second.height - it->second.wade;
				h = spline_hashmix( h, &key, sizeof(key) );
				h = spline_hashmix( h, &level, sizeof(level) );
				bAny = true;
			}
		}
	}
	return bAny ? (h ? h : 1) : 0;
}

//
// Placement layers
//

static float spline_random( uint32_t a, uint32_t b, uint32_t c, uint32_t salt )
{
	uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du ^ salt * 0x27D4EB2Fu;
	h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
	return (h & 0xFFFFFF) / 16777215.0f;
}

// the area a spline's nodes cover, widened by a margin
static void spline_bounds( const sSpline& s, float margin, float* pBounds )
{
	pBounds[0] = pBounds[1] = FLT_MAX;
	pBounds[2] = pBounds[3] = -FLT_MAX;
	for ( const sSplineNode& node : s.nodes )
	{
		pBounds[0] = std::min( pBounds[0], node.x + std::min( 0.0f, std::min( node.inX, node.outX ) ) );
		pBounds[1] = std::min( pBounds[1], node.z + std::min( 0.0f, std::min( node.inZ, node.outZ ) ) );
		pBounds[2] = std::max( pBounds[2], node.x + std::max( 0.0f, std::max( node.inX, node.outX ) ) );
		pBounds[3] = std::max( pBounds[3], node.z + std::max( 0.0f, std::max( node.inZ, node.outZ ) ) );
	}
	pBounds[0] -= margin; pBounds[1] -= margin; pBounds[2] += margin; pBounds[3] += margin;
}

static bool spline_overlap( const float* a, const float* b )
{
	return a[0] <= b[2] && b[0] <= a[2] && a[1] <= b[3] && b[1] <= a[3];
}

// what the layers depend on: the layers, the spline's kind and its bake, and the splines near it (a road crossing or joining
// it moves where its entities may go; one earlier in the list also by what it placed, which this one keeps apart from)
static uint64_t spline_layersignature( int si )
{
	const sSpline& s = g_Splines[ si ];
	uint64_t h = 0xcbf29ce484222325ULL;
	h = spline_hashmix( h, &s.kind, sizeof(s.kind) );
	h = spline_hashmix( h, &s.bakedSignature, sizeof(s.bakedSignature) );
	for ( const sSplineLayer& layer : s.layers ) h = spline_hashmix( h, &layer, sizeof(layer) );
	if ( s.layers.empty() ) return h ? h : 1;
	float bounds[4], other[4];
	spline_bounds( s, 3000.0f, bounds );
	for ( int sj = 0; sj < (int)g_Splines.size(); sj++ )
	{
		if ( sj == si ) continue;
		const sSpline& o = g_Splines[ sj ];
		if ( o.kind == SPLINE_KIND_NONE ) continue;
		spline_bounds( o, 0.0f, other );
		if ( !spline_overlap( bounds, other ) ) continue;
		h = spline_hashmix( h, &o.kind, sizeof(o.kind) );
		h = spline_hashmix( h, &o.bakedSignature, sizeof(o.bakedSignature) );
		if ( sj < si ) h = spline_hashmix( h, &o.placedSignature, sizeof(o.placedSignature) );
	}
	return h ? h : 1;
}

// the element's entity file is loaded and placed at a place and turn, scale in percent; 0 if it can't be
static int spline_addelement( const char* pEntity, float x, float y, float z, float yaw, float scale, const float* pUp = nullptr, int layFlat = 0 )
{
	char pPath[ MAX_PATH ];
	sprintf_s( pPath, MAX_PATH, "entitybank\\%s", pEntity );
	GG_GetRealPath( pPath, 0 );
	if ( pEntity[0] == 0 || FileExist( pPath ) == 0 ) return 0;
	const int storeGridEntity = t.gridentity;
	const entityeleproftype storeGridEleprof = t.grideleprof;
	t.addentityfile_s = pEntity;
	entity_adduniqueentity( false );
	const int entid = t.entid;
	if ( entid <= 0 ) return 0;
	t.gridentity = entid;
	entity_fillgrideleproffromprofile();
	t.gridentitystaticmode = t.entityprofile[ entid ].defaultstatic;
	if ( t.gridentitystaticmode == 1 ) g.projectmodifiedstatic = 1;
	t.gridentityposx_f = x; t.gridentityposy_f = y; t.gridentityposz_f = z;
	t.gridentityrotatex_f = 0; t.gridentityrotatey_f = yaw; t.gridentityrotatez_f = 0;
	t.gridentityrotatequatmode = 0;
	t.gridentityrotatequatx_f = 0; t.gridentityrotatequaty_f = 0; t.gridentityrotatequatz_f = 0; t.gridentityrotatequatw_f = 1;
	t.gridentityscalex_f = scale; t.gridentityscaley_f = scale; t.gridentityscalez_f = scale;
	t.gridentityoverwritemode = 0;
	t.gridentitypreferelementindex = 0;
	t.gridentityhasparent = 0;
	t.gridentityeditorfixed = 0;
	extern bool bNextObjectMustBeClone;
	extern bool bUpdateObjectList;
	bNextObjectMustBeClone = true;
	t.e = 0;
	entity_addentitytomap();
	bNextObjectMustBeClone = false;
	bUpdateObjectList = true;
	const int e = t.e;
	t.gridentity = storeGridEntity;
	t.grideleprof = storeGridEleprof;
	if ( e > 0 && (pUp || layFlat) && t.entityelement[ e ].obj > 0 && ObjectExist( t.entityelement[ e ].obj ) )
	{
		// laid flat about its own X first (a model standing up, a wall decal, turned onto its back), turned to its heading,
		// then tilted the shortest way from upright to the ground's normal (as the editor's own rotation, the object turned
		// by the quaternion and the angles read back)
		GGVECTOR3 up( 0, 1, 0 );
		GGQUATERNION quat;
		GGQuaternionRotationAxis( &quat, &up, GGToRadian( yaw ) );
		if ( layFlat )
		{
			// +90 turns the model's face (-Z, where a model faces the camera) up
			GGVECTOR3 side( 1, 0, 0 );
			GGQUATERNION quatFlat;
			GGQuaternionRotationAxis( &quatFlat, &side, GGToRadian( layFlat == 1 ? 90.0f : -90.0f ) );
			quat = quatFlat * quat;
		}
		if ( pUp )
		{
			GGVECTOR3 normal( pUp[0], pUp[1], pUp[2] );
			GGVec3Normalize( &normal, &normal );
			GGVECTOR3 axis;
			GGVec3Cross( &axis, &up, &normal );
			const float axisLength = sqrtf( axis.x * axis.x + axis.y * axis.y + axis.z * axis.z );
			if ( axisLength > 0.0001f )
			{
				axis /= axisLength;
				GGQUATERNION quatTilt;
				GGQuaternionRotationAxis( &quatTilt, &axis, acosf( std::min( 1.0f, std::max( -1.0f, normal.y ) ) ) );
				quat = quat * quatTilt;
			}
		}
		{
			const int obj = t.entityelement[ e ].obj;
			RotateObjectQuat( obj, quat.x, quat.y, quat.z, quat.w );
			t.entityelement[ e ].rx = ObjectAngleX( obj );
			t.entityelement[ e ].ry = ObjectAngleY( obj );
			t.entityelement[ e ].rz = ObjectAngleZ( obj );
			t.entityelement[ e ].quatmode = 1;
			t.entityelement[ e ].quatx = quat.x;
			t.entityelement[ e ].quaty = quat.y;
			t.entityelement[ e ].quatz = quat.z;
			t.entityelement[ e ].quatw = quat.w;
			if ( t.entityelement[ e ].staticflag == 1 ) g.projectmodifiedstatic = 1;
		}
	}
	return e;
}

// the highest N of the level's entities named <base>__N (any case), 0 if none
static int spline_lastnamenumber( const std::string& base, int except )
{
	int last = 0;
	const size_t len = base.size();
	for ( int e = 1; e <= g.entityelementlist; e++ )
	{
		if ( e == except || t.entityelement[ e ].maintype == 0 || t.entityelement[ e ].bankindex <= 0 ) continue;
		const char* pName = t.entityelement[ e ].eleprof.name_s.Get();
		if ( !pName || _strnicmp( pName, base.c_str(), len ) != 0 || pName[ len ] != '_' || pName[ len + 1 ] != '_' || !pName[ len + 2 ] ) continue;
		bool bDigits = true;
		for ( const char* pDigit = pName + len + 2; *pDigit; pDigit++ ) if ( !isdigit( (unsigned char)*pDigit ) ) { bDigits = false; break; }
		if ( bDigits ) last = std::max( last, atoi( pName + len + 2 ) );
	}
	return last;
}

// a texture file a pavement can load: as named, or in the folder of the one given (a mesh may keep a bare file name)
static bool spline_pavetexturefile( const std::string& name, const std::string& folder, char* pOut )
{
	if ( name.empty() ) return false;
	for ( int k = 0; k < 2; k++ )
	{
		const std::string candidate = k == 0 ? name : folder + name;
		if ( k == 1 && (folder.empty() || name.find( '\\' ) != std::string::npos) ) break;
		char pPath[ MAX_PATH ];
		strcpy_s( pPath, MAX_PATH, candidate.c_str() );
		GG_GetRealPath( pPath, 0 );
		if ( FileExist( pPath ) == 0 ) continue;
		memset( pOut, 0, 260 );
		strcpy_s( pOut, 260, candidate.c_str() );
		return true;
	}
	return false;
}

// a pavement's textures from its tile entity: the entity loaded as a layer's is, and its first mesh's textures as it was
// given them (the normal and surface, where the material keeps no name for them, the mesh's own or the colour's with
// _normal and _surface for _color); with its size, the larger across, as the tile's when asked
// a pavement's normal and surface beside its colour texture by the usual names (x_color: x_normal, x_surface; else x:
// x_normal, x_surface), where it has none named
static void spline_pavebeside( sSplineRoad& r )
{
	const std::string colour = r.paveColour;
	if ( colour.empty() || (r.paveNormal[0] && r.paveSurface[0]) ) return;
	std::string lower = colour;
	for ( char& ch : lower ) ch = (char)tolower( (unsigned char)ch );
	const size_t dot = lower.find_last_of( '.' );
	const size_t at = lower.rfind( "_color" );
	std::string before, after;
	if ( at != std::string::npos ) { before = colour.substr( 0, at ); after = colour.substr( at + 6 ); }
	else if ( dot != std::string::npos ) { before = colour.substr( 0, dot ); after = colour.substr( dot ); }
	else return;
	if ( !r.paveNormal[0] && !spline_pavetexturefile( before + "_normal" + after, "", r.paveNormal ) ) spline_pavetexturefile( before + "_color_normal" + after, "", r.paveNormal );
	if ( !r.paveSurface[0] && !spline_pavetexturefile( before + "_surface" + after, "", r.paveSurface ) ) spline_pavetexturefile( before + "_color_surface" + after, "", r.paveSurface );
}

// a pavement's textures: from its tile entity if it has one, else its colour texture picked itself with its normal and
// surface beside it
static void spline_pavetextures( sSplineRoad& r, bool bSize )
{
	if ( !r.paveTile[0] )
	{
		memset( r.paveNormal, 0, sizeof(r.paveNormal) );
		memset( r.paveSurface, 0, sizeof(r.paveSurface) );
		spline_pavebeside( r );
		return;
	}
	memset( r.paveColour, 0, sizeof(r.paveColour) );
	memset( r.paveNormal, 0, sizeof(r.paveNormal) );
	memset( r.paveSurface, 0, sizeof(r.paveSurface) );
	char pPath[ MAX_PATH ];
	sprintf_s( pPath, MAX_PATH, "entitybank\\%s", r.paveTile );
	GG_GetRealPath( pPath, 0 );
	if ( FileExist( pPath ) == 0 ) return;
	t.addentityfile_s = r.paveTile;
	entity_adduniqueentity( false );
	const int entid = t.entid;
	if ( entid <= 0 ) return;
	const int obj = g.entitybankoffset + entid;
	if ( ObjectExist( obj ) == 0 ) return;
	sObject* pObject = GetObjectData( obj );
	if ( !pObject || pObject->iMeshCount <= 0 || !pObject->ppMeshList || !pObject->ppMeshList[0] ) return;
	sMesh* pMesh = pObject->ppMeshList[0];
	std::string colour, normal, surface;
	WickedCall_GetMeshTextureNames( pMesh->wickedmeshindex ? pMesh->wickedmeshindex : pMesh->master_wickedmeshindex, colour, normal, surface );
	if ( colour.empty() && pMesh->dwTextureCount > GG_MESH_TEXTURE_DIFFUSE ) colour = pMesh->pTextures[ GG_MESH_TEXTURE_DIFFUSE ].pName;
	if ( normal.empty() && pMesh->dwTextureCount > GG_MESH_TEXTURE_NORMAL ) normal = pMesh->pTextures[ GG_MESH_TEXTURE_NORMAL ].pName;
	if ( surface.empty() && pMesh->dwTextureCount > GG_MESH_TEXTURE_SURFACE ) surface = pMesh->pTextures[ GG_MESH_TEXTURE_SURFACE ].pName;
	const size_t slash = colour.find_last_of( '\\' );
	const std::string folder = slash == std::string::npos ? "" : colour.substr( 0, slash + 1 );
	spline_pavetexturefile( colour, folder, r.paveColour );
	spline_pavetexturefile( normal, folder, r.paveNormal );
	spline_pavetexturefile( surface, folder, r.paveSurface );
	spline_pavebeside( r );
	if ( bSize )
	{
		const float scale = t.entityprofile[ entid ].scale > 0 ? t.entityprofile[ entid ].scale / 100.0f : 1.0f;
		const float across = std::max( pObject->collision.vecMax.x - pObject->collision.vecMin.x, pObject->collision.vecMax.z - pObject->collision.vecMin.z ) * scale;
		if ( across >= 4.0f ) r.paveTileSize = across;
	}
}

// a fill's own textures, as a pavement's (spline_pavetextures)
static void spline_filltextures( sSplineRoad& r, bool bSize )
{
	sSplineRoad tile;
	memcpy( tile.paveTile, r.fillTile, 260 );
	memcpy( tile.paveColour, r.fillColour, 260 );
	memcpy( tile.paveNormal, r.fillNormal, 260 );
	memcpy( tile.paveSurface, r.fillSurface, 260 );
	tile.paveTileSize = r.fillTileSize;
	spline_pavetextures( tile, bSize );
	memcpy( r.fillTile, tile.paveTile, 260 );
	memcpy( r.fillColour, tile.paveColour, 260 );
	memcpy( r.fillNormal, tile.paveNormal, 260 );
	memcpy( r.fillSurface, tile.paveSurface, 260 );
	r.fillTileSize = tile.paveTileSize;
}

// whether a fill has its own paving to lay (a mode past the roads', and a texture)
static bool spline_fillownpaving( const sSplineRoad& r )
{
	return r.fillMode != SPLINE_FILLMODE_ROADS && r.fillColour[0] != 0;
}

// a fill's own paving's settings, mixed into a hash (the pavements built again when they change)
static uint64_t spline_fillsignature( const sSplineRoad& r, uint64_t h )
{
	const int fi[2] = { r.fillMode, r.fillGrid };
	const float ff[2] = { r.fillAngle, r.fillTileSize };
	h = spline_hashmix( h, fi, sizeof(fi) );
	h = spline_hashmix( h, ff, sizeof(ff) );
	h = spline_hashmix( h, r.fillColour, strlen( r.fillColour ) );
	h = spline_hashmix( h, r.fillNormal, strlen( r.fillNormal ) );
	return spline_hashmix( h, r.fillSurface, strlen( r.fillSurface ) );
}

// the name an entity is given when placed: its .fpe's desc
static const char* spline_entitydesc( const char* pEntity )
{
	static std::unordered_map<std::string, std::string> descs;
	auto it = descs.find( pEntity );
	if ( it != descs.end() ) return it->second.c_str();
	std::string desc;
	char pPath[ MAX_PATH ];
	sprintf_s( pPath, MAX_PATH, "entitybank\\%s", pEntity );
	GG_GetRealPath( pPath, 0 );
	FILE* fp = nullptr;
	if ( pEntity[0] && fopen_s( &fp, pPath, "r" ) == 0 && fp )
	{
		char line[ 512 ];
		while ( fgets( line, 512, fp ) )
		{
			char* p = line;
			while ( *p == ' ' || *p == '\t' ) p++;
			if ( _strnicmp( p, "desc", 4 ) != 0 ) continue;
			p += 4;
			while ( *p == ' ' || *p == '\t' ) p++;
			if ( *p != '=' ) continue;
			p++;
			while ( *p == ' ' || *p == '\t' ) p++;
			char* pEnd = p + strlen( p );
			while ( pEnd > p && (pEnd[-1] == '\n' || pEnd[-1] == '\r' || pEnd[-1] == ' ' || pEnd[-1] == '\t') ) *--pEnd = 0;
			desc = p;
			break;
		}
		fclose( fp );
	}
	return (descs[ pEntity ] = desc).c_str();
}

// The entities a spline's layers place are its own (its tag in eleprof.iObjectReserved1-3) wherever they stand: placed again
// it takes every one away, moved by hand or not, so it never leaves one behind (it found them by where they were put, and
// one that didn't stand there any more stayed: duplicates under a road set from another preset and back). One leaves it only
// when detached: a frozen layer removed (its entities), Detach Entities on a layer, Detach from Road on one entity.
// Locked in the editor while Lock Placed Entities is on (the editor's own lock, not saved, so set again after a load)
static bool g_bSplineLockPlaced = true;
static bool g_bSplineLoadedOK = false; // the level's map.spl was read: entities tagged for a spline it hasn't are its no longer
extern std::vector<sRubberBandType> vEntityLockedList;

static bool spline_owns( const sSpline& s, int e )
{
	return t.entityelement[ e ].maintype != 0 && t.entityelement[ e ].bankindex > 0
		&& t.entityelement[ e ].eleprof.iObjectReserved1 == SPLINE_ENTITY_TAG && t.entityelement[ e ].eleprof.iObjectReserved2 == s.id;
}

// the record of where the spline put one of its entities: the one where it stands (sculpting moves it only up and down), of
// the layer of its own entity where two layers put one there; null for one moved since
static const sSplinePlaced* spline_placedrecord( const sSpline& s, int e )
{
	const int bank = t.entityelement[ e ].bankindex;
	const char* pFile = bank > 0 && bank < (int)t.entitybank_s.size() ? t.entitybank_s[ bank ].Get() : "";
	const sSplinePlaced* pFound = nullptr;
	for ( const sSplinePlaced& placed : s.placed )
	{
		if ( fabsf( placed.x - t.entityelement[ e ].x ) >= 2.0f || fabsf( placed.z - t.entityelement[ e ].z ) >= 2.0f ) continue;
		if ( placed.layer >= 0 && placed.layer < (int)s.layers.size() && _stricmp( s.layers[ placed.layer ].entity, pFile ) == 0 ) return &placed;
		if ( !pFound ) pFound = &placed;
	}
	return pFound;
}

// the layer one of its entities belongs to: its record's, else the one in its tag
static int spline_entitylayer( const sSpline& s, int e )
{
	const sSplinePlaced* pRecord = spline_placedrecord( s, e );
	return pRecord ? pRecord->layer : t.entityelement[ e ].eleprof.iObjectReserved3;
}

// the editor's lock on an entity (its move, turn and scale read only), as the editor's Lock and Unlock set it
static void spline_lockentity( int e, bool bLock )
{
	t.entityelement[ e ].editorlock = bLock ? 1 : 0;
	for ( int i = 0; i < (int)vEntityLockedList.size(); i++ )
	{
		if ( vEntityLockedList[ i ].e == e ) { vEntityLockedList.erase( vEntityLockedList.begin() + i ); break; }
	}
	if ( bLock )
	{
		sRubberBandType item;
		item.e = e;
		vEntityLockedList.push_back( item );
	}
	#ifndef ALLOWSELECTINGLOCKEDOBJECTS
	if ( t.entityelement[ e ].obj > 0 )
	{
		sObject* pObject = g_ObjectList[ t.entityelement[ e ].obj ];
		if ( pObject ) WickedCall_SetObjectRenderLayer( pObject, bLock ? GGRENDERLAYERS_CURSOROBJECT : GGRENDERLAYERS_NORMAL );
	}
	#endif
}

// an entity made an ordinary one where it stands: no spline's, unlocked
static void spline_detachentitytag( int e )
{
	t.entityelement[ e ].eleprof.iObjectReserved1 = 0;
	t.entityelement[ e ].eleprof.iObjectReserved2 = 0;
	t.entityelement[ e ].eleprof.iObjectReserved3 = 0;
	spline_lockentity( e, false );
	g.projectmodified = 1;
}

// the spline's entities as its layers are renumbered (remap: the new index of each layer, -1 for one gone: its entities are
// detached); its records and detached slots with them
static void spline_retag( sSpline& s, const std::vector<int>& remap )
{
	for ( int e = 1; e <= g.entityelementlist; e++ )
	{
		if ( !spline_owns( s, e ) ) continue;
		const int layer = spline_entitylayer( s, e );
		const int to = (layer >= 0 && layer < (int)remap.size()) ? remap[ layer ] : -1;
		if ( to < 0 ) spline_detachentitytag( e );
		else t.entityelement[ e ].eleprof.iObjectReserved3 = to;
	}
	std::vector<sSplinePlaced> placed;
	for ( sSplinePlaced record : s.placed )
	{
		if ( record.layer < 0 || record.layer >= (int)remap.size() || remap[ record.layer ] < 0 ) continue;
		record.layer = remap[ record.layer ];
		placed.push_back( record );
	}
	s.placed.swap( placed );
	std::vector<sSplineSkip> skipped;
	for ( sSplineSkip skip : s.skipped )
	{
		if ( skip.layer < 0 || skip.layer >= (int)remap.size() || remap[ skip.layer ] < 0 ) continue;
		skip.layer = remap[ skip.layer ];
		skipped.push_back( skip );
	}
	s.skipped.swap( skipped );
}

// every entity the spline still has (a frozen layer's, when it is deleted or merged away) made ordinary
static void spline_detachall( sSpline& s )
{
	spline_retag( s, std::vector<int>() );
}

// takes away the entities the spline placed, wherever they stand now (moved by hand too), but a frozen layer's; with
// onlyLayer those of that layer only
static void spline_unplace( sSpline& s, int onlyLayer )
{
	extern bool DeleteEntityFromLists( int e );
	// entities carrying lights rebuild the light list once, after all are gone
	lighting_holdrefresh( true );
	for ( int e = 1; e <= g.entityelementlist; e++ )
	{
		if ( !spline_owns( s, e ) ) continue;
		const int layer = spline_entitylayer( s, e );
		if ( onlyLayer >= 0 && layer != onlyLayer ) continue;
		if ( layer >= 0 && layer < (int)s.layers.size() && s.layers[ layer ].frozen ) continue;
		spline_lockentity( e, false );
		t.tentitytoselect = e;
		DeleteEntityFromLists( e );
		entity_deleteentityfrommap();
		t.tentitytoselect = 0;
	}
	lighting_holdrefresh( false );
	// a frozen layer's entities stay, and stay known (and another layer's, with onlyLayer)
	std::vector<sSplinePlaced> kept;
	for ( const sSplinePlaced& placed : s.placed )
	{
		const bool bFrozen = placed.layer >= 0 && placed.layer < (int)s.layers.size() && s.layers[ placed.layer ].frozen;
		if ( bFrozen || (onlyLayer >= 0 && placed.layer != onlyLayer) ) kept.push_back( placed );
	}
	s.placed.swap( kept );
	g.projectmodified = 1;
}

// a road's carriageway as a line and its half width, for keeping other splines' entities off it
struct sSplineAvoid
{
	std::vector<sSplinePoint> line;
	float halfWidth = 0;
	float bounds[4];
	int si = -1; // the road, for its kerbs (spline_nearcorner)
};

// whether a point lies past one of a road's ends (less endTrim), within its half width and reach of that end: off the road,
// which ends square there. The round joints between its line's pieces otherwise reached past the end by up to half its
// width less the last piece's length, so a road joining another at a T, as wide as the other or wider, took in the other's
// far side too, and the other's edge line went missing along it. A loop (its ends at one point) has no ends
static bool spline_pastend( const sSplineAvoid& road, float x, float z, float endTrim, float reach )
{
	const size_t n = road.line.size();
	if ( n < 2 ) return false;
	const sSplinePoint& first = road.line[ 0 ];
	const sSplinePoint& last = road.line[ n - 1 ];
	if ( fabsf( first.x - last.x ) < 1.0f && fabsf( first.z - last.z ) < 1.0f ) return false;
	const float limit = road.halfWidth + reach + 200.0f;
	for ( int end = 0; end < 2; end++ )
	{
		const sSplinePoint& e = end ? last : first;
		const sSplinePoint& p = end ? road.line[ n - 2 ] : road.line[ 1 ];
		float dx = e.x - p.x, dz = e.z - p.z;
		const float len = sqrtf( dx * dx + dz * dz );
		if ( len <= 0 ) continue;
		dx /= len; dz /= len;
		const float ox = x - e.x, oz = z - e.z;
		if ( ox * dx + oz * dz > -endTrim && ox * ox + oz * oz < limit * limit ) return true;
	}
	return false;
}

// whether a point is on one of these carriageways: within half its width of its line, which ends square at its first and
// last points (another road joined end to end runs on up to the junction, rather than stopping half a width short of a
// round end) and is round at its bends (so a point outside a bend isn't missed between two pieces); endTrim ends each
// road that far short of its ends
static bool spline_oncarriageway( const std::vector<sSplineAvoid>& roads, float x, float z, float endTrim = 0.0f, int* pWhich = nullptr )
{
	for ( const sSplineAvoid& road : roads )
	{
		if ( x < road.bounds[0] || x > road.bounds[2] || z < road.bounds[1] || z > road.bounds[3] ) continue;
		if ( spline_pastend( road, x, z, endTrim, 0.0f ) ) continue;
		const size_t last = road.line.size() - 1;
		for ( size_t k = 1; k < road.line.size(); k++ )
		{
			const sSplinePoint& a = road.line[ k - 1 ];
			const sSplinePoint& b = road.line[ k ];
			const float dx = b.x - a.x, dz = b.z - a.z;
			const float len2 = dx * dx + dz * dz;
			float tt = len2 > 0 ? ((x - a.x) * dx + (z - a.z) * dz) / len2 : 0;
			const float trim = len2 > 0 ? endTrim / sqrtf( len2 ) : 0;
			if ( (k == 1 && tt < trim) || (k == last && tt > 1 - trim) ) continue;
			tt = std::min( 1.0f, std::max( 0.0f, tt ) );
			const float px = a.x + dx * tt - x, pz = a.z + dz * tt - z;
			if ( px * px + pz * pz < road.halfWidth * road.halfWidth ) { if ( pWhich ) *pWhich = road.si; return true; }
		}
	}
	return false;
}

// whether a point is where a kerbed corner turns away from one of these carriageways: within its half width and the
// corner's radius of its line (ends square, as spline_oncarriageway). The radius is the larger of ownRadius (the road
// whose line is tested, where it has a kerb on that side) and the other road's Corner Radius where it has a kerb on the
// point's side, as the pavements' outline rounds the corner (spline_paveround); 0 where neither has a kerb there
static bool spline_nearcorner( const std::vector<sSplineAvoid>& roads, float x, float z, float ownRadius, float endTrim, int* pWhich = nullptr )
{
	for ( const sSplineAvoid& road : roads )
	{
		if ( road.si < 0 ) continue;
		const sSpline& o = g_Splines[ road.si ];
		const float otherRadius = std::max( 0.0f, o.road.paveRadius );
		const float reach = std::max( ownRadius, otherRadius );
		if ( reach <= 0 ) continue;
		if ( x < road.bounds[0] - reach || x > road.bounds[2] + reach || z < road.bounds[1] - reach || z > road.bounds[3] + reach ) continue;
		if ( spline_pastend( road, x, z, endTrim, reach ) ) continue;
		const size_t last = road.line.size() - 1;
		for ( size_t k = 1; k < road.line.size(); k++ )
		{
			const sSplinePoint& a = road.line[ k - 1 ];
			const sSplinePoint& b = road.line[ k ];
			const float dx = b.x - a.x, dz = b.z - a.z;
			const float len2 = dx * dx + dz * dz;
			float tt = len2 > 0 ? ((x - a.x) * dx + (z - a.z) * dz) / len2 : 0;
			const float trim = len2 > 0 ? endTrim / sqrtf( len2 ) : 0;
			if ( (k == 1 && tt < trim) || (k == last && tt > 1 - trim) ) continue;
			tt = std::min( 1.0f, std::max( 0.0f, tt ) );
			const float px = a.x + dx * tt - x, pz = a.z + dz * tt - z;
			// the other road's kerb on the point's side of it (its left is to the left looking along it)
			const int side = ((x - a.x) * -dz + (z - a.z) * dx) > 0 ? SPLINE_PAVE_LEFT : SPLINE_PAVE_RIGHT;
			const float r = std::max( ownRadius, (spline_segpave( o, a.seg ) & side) ? otherRadius : 0.0f );
			if ( r <= 0 ) continue;
			const float d = road.halfWidth + r;
			if ( px * px + pz * pz < d * d ) { if ( pWhich ) *pWhich = road.si; return true; }
		}
	}
	return false;
}

// each road's markings as last given to the terrain (by spline id), and what they were made for; with each line's dash
// pattern where it starts and its length, so a road joined to it end to end keeps its dashes in step
struct sSplineMarkings
{
	uint64_t signature = 0;
	std::vector<GGTerrain::GGTerrainMarking> pieces;
	float bounds[4] = { 1e30f, 1e30f, -1e30f, -1e30f };
	int lanes = 0;
	float dash = 0, gap = 0;
	std::vector<float> startPhase, length; // by line (two centre, the lanes' each side, two edges)
	std::vector<signed char> side; // each piece's edge line: -1 its left, 1 its right; 0 another line
};
static std::unordered_map<int, sSplineMarkings> g_SplineMarkings;

// a road's shape as its markings follow it (its nodes, their junctions, curve and width)
static uint64_t spline_markingshape( const sSpline& s )
{
	uint64_t h = spline_hashmix( 0xcbf29ce484222325ULL, &s.curve, sizeof(s.curve) );
	h = spline_hashmix( h, &s.closed, sizeof(s.closed) );
	h = spline_hashmix( h, &s.road.width, sizeof(s.road.width) );
	for ( const sSplineNode& node : s.nodes )
	{
		const float f[6] = { node.x, node.z, node.inX, node.inZ, node.outX, node.outZ };
		h = spline_hashmix( h, f, sizeof(f) );
		h = spline_hashmix( h, &node.segCurve, sizeof(node.segCurve) );
		h = spline_hashmix( h, &node.junction, sizeof(node.junction) );
	}
	return h;
}

// a road's painted lines (its Markings) as pieces about 3 m long for the terrain's pages (GGTerrain_SetMarkings), and
// their bounds. None on an earlier road's carriageway in the list, so a road that joins or crosses an earlier one stops
// its lines at the earlier one's edge, whose lines run on as a main road's do. The centre line goes solid where the road
// bends tighter than its Solid on Bends, with dashes three times longer than their gaps before and after (warning lines);
// a segment's own markings take over the road's. Where another road's carriageway crosses or joins it, its At
// Junctions: run on, stop, or the centre and edge lines cross as guide dashes; the other road taken as ending half a metre
// short of its ends, so a road joined at a T breaks the edge line across its mouth and leaves the centre line. An edge
// line at a kerbed corner ends where the kerb starts to turn (the Corner Radius from the other carriageway)
bool g_bSplinePaintUnderPavement = true; // the road's paint runs on under its pavements (SPLINE_PAVEPAINT)
// the road whose end alone meets road si's end e at a junction, and which end of it: a corner of two ends (-1 none)
extern int g_iSplineRoundEnds;
static int spline_cornerend( int si, int e, int* pOtherEnd )
{
	const sSpline& s = g_Splines[ si ];
	if ( !g_iSplineRoundEnds || s.closed || s.nodes.size() < 2 ) return -1;
	const int junction = ( e ? s.nodes.back() : s.nodes.front() ).junction;
	int found = -1;
	for ( size_t sj = 0; sj < g_Splines.size() && junction; sj++ )
	{
		const sSpline& o = g_Splines[ sj ];
		if ( o.kind != SPLINE_KIND_ROAD ) continue;
		for ( size_t k = 0; k < o.nodes.size(); k++ )
		{
			if ( o.nodes[ k ].junction != junction || ( (int)sj == si && k == ( e ? o.nodes.size() - 1 : 0 ) ) ) continue;
			if ( found >= 0 || (int)sj == si || o.closed || !o.road.carriageway || o.nodes.size() < 2 || ( k != 0 && k != o.nodes.size() - 1 ) ) return -1;
			found = (int)sj;
			*pOtherEnd = k ? 1 : 0;
		}
	}
	return found;
}

static FILE* g_pSplineMarkWhy = nullptr; // SPLINE_MARKDUMP's file while it makes the markings again: each edge line part dropped or dashed, and why
static void spline_markings( int si, sSplineMarkings& marks )
{
	std::vector<GGTerrain::GGTerrainMarking>& out = marks.pieces;
	float* pBounds = marks.bounds;
	pBounds[0] = pBounds[1] = 1e30f;
	pBounds[2] = pBounds[3] = -1e30f;
	marks.lanes = 0;
	marks.startPhase.clear();
	marks.length.clear();
	marks.side.clear();
	const sSpline& s = g_Splines[ si ];
	const sSplineRoad& r = s.road;
	const int lanes = std::max( 1, std::min( 4, r.markLanes ) );
	if ( s.kind != SPLINE_KIND_ROAD || !r.carriageway || (r.markCentre == SPLINE_MARK_NONE && lanes < 2 && !r.markEdges) ) return;
	std::vector<sRoadSample> c;
	std::vector<int> nodeSample;
	// a sample each 4 degrees of a bend's turn at least: the edge lines follow the kerb round it
	if ( !spline_centreline( s, 118.0f, c, nodeSample, 0.0698f ) ) return;
	// a node where the line turns sharply (a straight spline's corner): its sample made several at the node, their normals
	// turned from the piece before's to the piece after's a few degrees at a time, so a line on the corner's outside goes
	// round it on an arc as the kerb does; on its inside a line goes to where the two pieces' offsets cross, as the kerb's
	// corner does. One sample with the normals averaged drew the outside's lines as chords cutting in from the kerb
	std::vector<float> cornerNx( c.size(), 0.0f ), cornerNz( c.size(), 0.0f ), miterX( c.size(), 0.0f ), miterZ( c.size(), 0.0f ), cornerTurn( c.size(), 0.0f );
	std::vector<float> cornerIn( c.size() * 2, 0.0f ), cornerOut( c.size() * 2, 0.0f ); // the pieces' directions into and out of it
	{
		std::vector<sRoadSample> grown;
		std::vector<float> gnx, gnz, gmx, gmz, gturn, gin, gout;
		std::vector<int> grownNode( nodeSample.size(), -1 );
		std::vector<int> nodeAt( c.size(), -1 );
		for ( size_t k = 0; k < nodeSample.size(); k++ ) if ( nodeSample[k] >= 0 && nodeSample[k] < (int)c.size() ) nodeAt[ nodeSample[k] ] = (int)k;
		// a closed road's last sample is its first node again (or an open road's ends meet, a block drawn round as one line):
		// the corner there turns from its last piece to its first, its copies at the end and its last copy's normal at the start
		const int count = (int)c.size();
		const bool bClosed = s.nodes.size() > 2 && count > 3 && (s.closed || ((c[0].x - c[ count - 1 ].x) * (c[0].x - c[ count - 1 ].x) + (c[0].z - c[ count - 1 ].z) * (c[0].z - c[ count - 1 ].z) < 4.0f));
		for ( int i = 0; i < count; i++ )
		{
			if ( nodeAt[i] >= 0 ) grownNode[ nodeAt[i] ] = (int)grown.size();
			int copies = 1;
			bool bLoopStart = false;
			float inX = 0, inZ = 0, outX = 0, outZ = 0, turn = 0;
			const bool bLoopEnd = bClosed && count > 3 && (i == 0 || i == count - 1);
			if ( (nodeAt[i] >= 0 && i > 0 && i + 1 < count) || bLoopEnd )
			{
				const sRoadSample& before = i > 0 ? c[ i - 1 ] : c[ count - 2 ];
				const sRoadSample& after = i + 1 < count ? c[ i + 1 ] : c[ 1 ];
				inX = c[i].x - before.x; inZ = c[i].z - before.z;
				outX = after.x - c[i].x; outZ = after.z - c[i].z;
				const float li = sqrtf( inX * inX + inZ * inZ ), lo = sqrtf( outX * outX + outZ * outZ );
				if ( li > 0.001f && lo > 0.001f )
				{
					inX /= li; inZ /= li; outX /= lo; outZ /= lo;
					turn = acosf( std::min( 1.0f, std::max( -1.0f, inX * outX + inZ * outZ ) ) );
					if ( turn > 0.0524f ) copies = (int)ceilf( turn / 0.0698f ) + 1;
					bLoopStart = copies > 1 && bLoopEnd && i == 0;
				}
			}
			for ( int q = bLoopStart ? copies - 1 : 0; q < copies; q++ )
			{
				grown.push_back( c[i] );
				gin.push_back( inX ); gin.push_back( inZ ); gout.push_back( outX ); gout.push_back( outZ );
				if ( copies == 1 ) { gnx.push_back( 0 ); gnz.push_back( 0 ); gmx.push_back( 0 ); gmz.push_back( 0 ); gturn.push_back( 0 ); continue; }
				// the normal turned q steps of the corner from the piece before's to the piece after's (left normals)
				const float n0x = -inZ, n0z = inX, n1x = -outZ, n1z = outX;
				const float side = (outX * n0x + outZ * n0z) >= 0 ? 1.0f : -1.0f; // turning to the left normal's side
				const float a = side * turn * (float)q / (float)(copies - 1);
				const float ca = cosf( a ), sa = sinf( a );
				gnx.push_back( n0x * ca - n0z * sa );
				gnz.push_back( n0x * sa + n0z * ca );
				const float m = 1.0f + (n0x * n1x + n0z * n1z);
				gmx.push_back( m > 0.05f ? (n0x + n1x) / m : 0.0f );
				gmz.push_back( m > 0.05f ? (n0z + n1z) / m : 0.0f );
				gturn.push_back( side );
			}
		}
		c.swap( grown );
		cornerNx.swap( gnx ); cornerNz.swap( gnz ); miterX.swap( gmx ); miterZ.swap( gmz ); cornerTurn.swap( gturn );
		cornerIn.swap( gin ); cornerOut.swap( gout );
		for ( size_t k = 0; k < nodeSample.size(); k++ ) nodeSample[k] = grownNode[k];
	}
	const int n = (int)c.size();

	// each sample's segment and its left normal
	const int segs = spline_segments( s );
	std::vector<int> seg( n, segs - 1 );
	for ( int k = 0; k < segs; k++ )
	{
		const int first = nodeSample[ k ];
		const int last = k + 1 < segs ? nodeSample[ k + 1 ] : n - 1;
		for ( int i = std::max( 0, first ); i < last && i < n; i++ ) seg[ i ] = k;
	}
	std::vector<float> nx( n ), nz( n );
	for ( int i = 0; i < n; i++ )
	{
		if ( cornerTurn[i] != 0 ) { nx[i] = cornerNx[i]; nz[i] = cornerNz[i]; continue; }
		// beside a corner's samples the normal is its own piece's, not turned toward the corner
		const sRoadSample& a = c[ (i > 0 && cornerTurn[ i - 1 ] == 0) ? i - 1 : i ];
		const sRoadSample& b = c[ (i + 1 < n && cornerTurn[ i + 1 ] == 0) ? i + 1 : i ];
		float tx = b.x - a.x, tz = b.z - a.z;
		float len = sqrtf( tx * tx + tz * tz );
		if ( len <= 0 )
		{
			const sRoadSample& a2 = c[ std::max( 0, i - 1 ) ];
			const sRoadSample& b2 = c[ std::min( n - 1, i + 1 ) ];
			tx = b2.x - a2.x; tz = b2.z - a2.z;
			len = sqrtf( tx * tx + tz * tz );
		}
		if ( len > 0 ) { tx /= len; tz /= len; }
		nx[ i ] = -tz;
		nz[ i ] = tx;
	}
	// the corner nearest each sample along its pieces (within twice the road's width): on a corner's inside a line stops where
	// the two pieces' offsets cross, else it ran on past it and doubled back
	std::vector<int> nearCorner( n, -1 );
	std::vector<float> nearDist( n, 0.0f );
	for ( int g0 = 0; g0 < n; g0++ )
	{
		if ( cornerTurn[ g0 ] == 0 || (g0 > 0 && cornerTurn[ g0 - 1 ] != 0) ) continue;
		int g1 = g0;
		while ( g1 + 1 < n && cornerTurn[ g1 + 1 ] != 0 ) g1++;
		for ( int i = g0 - 1; i >= 0 && cornerTurn[i] == 0 && c[ g0 ].s - c[i].s < r.width * 2.0f; i-- )
		{
			if ( nearCorner[i] < 0 || c[ g0 ].s - c[i].s < nearDist[i] ) { nearCorner[i] = g0; nearDist[i] = c[ g0 ].s - c[i].s; }
		}
		for ( int i = g1 + 1; i < n && cornerTurn[i] == 0 && c[i].s - c[ g1 ].s < r.width * 2.0f; i++ )
		{
			if ( nearCorner[i] < 0 || c[i].s - c[ g1 ].s < nearDist[i] ) { nearCorner[i] = g0; nearDist[i] = c[i].s - c[ g1 ].s; }
		}
		g0 = g1;
	}
	// a line's point at a sample: offset along its normal; on a corner's inside, the crossing of the two pieces' offsets once
	// the point is past it along the road (a curve running into the corner included)
	auto lineXZ = [&]( int i, float offset, float* px, float* pz )
	{
		*px = c[i].x + nx[i] * offset; *pz = c[i].z + nz[i] * offset;
		const int k = cornerTurn[i] != 0 ? i : nearCorner[i];
		if ( k < 0 || offset * cornerTurn[k] <= 0 ) return;
		const float mx = c[k].x + miterX[k] * offset, mz = c[k].z + miterZ[k] * offset;
		if ( k == i ) { *px = mx; *pz = mz; return; }
		const float past = i < k ? (*px - mx) * cornerIn[ k * 2 ] + (*pz - mz) * cornerIn[ k * 2 + 1 ] : (mx - *px) * cornerOut[ k * 2 ] + (mz - *pz) * cornerOut[ k * 2 + 1 ];
		if ( past > 0 ) { *px = mx; *pz = mz; }
	};

	// the centre line's style at each sample: a segment's own markings, then a bend tighter than Solid on Bends (and 15 m
	// either side) solid; the dashed stretches within three dash lengths of a solid one forced so are warning lines
	std::vector<int> centre( n, r.markCentre );
	std::vector<char> forced( n, 0 );
	if ( r.markBendRadius > 0 )
	{
		std::vector<char> bend( n, 0 );
		for ( int i = 1; i < n - 1; i++ )
		{
			const float a = atan2f( c[i].z - c[i-1].z, c[i].x - c[i-1].x );
			const float b = atan2f( c[i+1].z - c[i].z, c[i+1].x - c[i].x );
			float turn = fabsf( b - a );
			if ( turn > 3.14159265f ) turn = 6.2831853f - turn;
			const float ds = (c[i+1].s - c[i-1].s) * 0.5f;
			if ( turn > 0.00001f && ds / turn < r.markBendRadius ) bend[ i ] = 1;
		}
		for ( int i = 0, lo = 0, hi = 0; i < n; i++ )
		{
			while ( c[ lo ].s < c[ i ].s - 590.0f ) lo++;
			while ( hi < n - 1 && c[ hi + 1 ].s <= c[ i ].s + 590.0f ) hi++;
			for ( int k = lo; k <= hi && !forced[ i ]; k++ ) if ( bend[ k ] ) forced[ i ] = 1;
		}
	}
	// a crest: from a driver's eye 1.1 m up, the top of an oncoming car (1.1 m) within Solid on Crests hidden behind the
	// road between, either way along it (the road's own heights, as baked)
	if ( r.markCrestSight > 0 )
	{
		const float eye = 43.3f;
		for ( int dir = -1; dir <= 1; dir += 2 )
		{
			for ( int i = 0; i < n; i++ )
			{
				float horizon = -1e30f;
				for ( int j = i + dir; j >= 0 && j < n && !forced[ i ]; j += dir )
				{
					const float ds = fabsf( c[ j ].s - c[ i ].s );
					if ( ds > r.markCrestSight ) break;
					if ( ds <= 0 ) continue;
					if ( (c[ j ].ground - c[ i ].ground) / ds < horizon ) forced[ i ] = 1;
					horizon = std::max( horizon, (c[ j ].ground - c[ i ].ground - eye) / ds );
				}
			}
		}
	}
	for ( int i = 0; i < n; i++ )
	{
		const int segMark = s.nodes[ seg[ i ] ].segMark;
		int style = r.markCentre;
		if ( segMark == SPLINE_SEGMARK_NONE ) style = SPLINE_MARK_NONE;
		else if ( segMark == SPLINE_SEGMARK_DASHED )
		{
			if ( style != SPLINE_MARK_NONE ) style = SPLINE_MARK_DASHED;
			forced[ i ] = 0;
		}
		else if ( segMark == SPLINE_SEGMARK_SOLID ) forced[ i ] = 1;
		if ( forced[ i ] )
		{
			if ( style == SPLINE_MARK_DASHED ) style = SPLINE_MARK_SOLID;
			else if ( style == SPLINE_MARK_SOLIDDASHED ) style = SPLINE_MARK_DOUBLE;
			else forced[ i ] = 0;
		}
		centre[ i ] = style;
	}
	const float period = r.markDash + r.markGap;
	std::vector<char> warning( n, 0 );
	for ( int i = 0; i < n; i++ )
	{
		if ( centre[ i ] != SPLINE_MARK_DASHED && centre[ i ] != SPLINE_MARK_SOLIDDASHED ) continue;
		for ( int k = i; k >= 0 && c[ i ].s - c[ k ].s < period * 3 && !warning[ i ]; k-- ) if ( forced[ k ] ) warning[ i ] = 1;
		for ( int k = i; k < n && c[ k ].s - c[ i ].s < period * 3 && !warning[ i ]; k++ ) if ( forced[ k ] ) warning[ i ] = 1;
	}

	// the earlier roads' carriageways
	std::vector<sSplineAvoid> avoid;
	{
		float bounds[4];
		spline_bounds( s, s.road.width, bounds );
		for ( int sj = 0; sj < si; sj++ )
		{
			const sSpline& o = g_Splines[ sj ];
			if ( o.kind != SPLINE_KIND_ROAD ) continue;
			sSplineAvoid road;
			spline_bounds( o, o.road.width * 0.5f + 100.0f, road.bounds );
			if ( !spline_overlap( bounds, road.bounds ) ) continue;
			spline_sample( o, 100.0f, road.line );
			road.halfWidth = o.road.width * 0.5f;
			road.si = sj;
			avoid.push_back( road );
		}
	}
	auto onEarlierRoad = [&avoid]( float x, float z ) { return spline_oncarriageway( avoid, x, z ); };

	// every other road's carriageway, for At Junctions
	std::vector<sSplineAvoid> others;
	if ( r.markJunctions != SPLINE_MARKJUNCTION_CONTINUE )
	{
		float bounds[4];
		spline_bounds( s, s.road.width, bounds );
		for ( int sj = 0; sj < (int)g_Splines.size(); sj++ )
		{
			const sSpline& o = g_Splines[ sj ];
			if ( sj == si || o.kind != SPLINE_KIND_ROAD ) continue;
			sSplineAvoid road;
			spline_bounds( o, o.road.width * 0.5f + 100.0f, road.bounds );
			if ( !spline_overlap( bounds, road.bounds ) ) continue;
			spline_sample( o, 100.0f, road.line );
			road.halfWidth = o.road.width * 0.5f;
			road.si = sj;
			others.push_back( road );
		}
	}

	// the lines: two for the centre (one, or a pair either side of it), the lanes' each side, the edges; each keeps its own
	// length along it, so its dashes run on from piece to piece
	const float white[3] = { 0.72f, 0.72f, 0.68f }, yellow[3] = { 0.75f, 0.48f, 0.04f };
	const float* centreColour = r.markCentreYellow ? yellow : white;
	const float* edgeColour = r.markEdgeYellow ? yellow : white;
	const float half = r.width * 0.5f;
	const int slots = 2 + (lanes - 1) * 2 + 2;

	// a line's settings over the piece from sample i: its offset across, width, dash and gap, colour, and whether it is
	// drawn there
	auto lineAt = [&]( int i, int slot, float& offset, float& width, float& dash, float& gap, const float*& colour )
	{
		const int segMark = s.nodes[ seg[ i ] ].segMark;
		offset = 0;
		width = r.markLineWidth;
		dash = 0;
		gap = 0;
		colour = white;
		bool bLine = segMark != SPLINE_SEGMARK_NONE;
		if ( slot < 2 )
		{
			colour = centreColour;
			const int style = centre[ i ];
			const float pair = r.markLineWidth;
			if ( style == SPLINE_MARK_NONE ) bLine = false;
			else if ( style == SPLINE_MARK_DOUBLE ) offset = slot == 0 ? pair : -pair;
			else if ( style == SPLINE_MARK_SOLIDDASHED )
			{
				offset = slot == 0 ? pair : -pair;
				if ( slot == 1 ) { dash = r.markDash; gap = r.markGap; }
			}
			else
			{
				if ( slot == 1 ) bLine = false;
				if ( style == SPLINE_MARK_DASHED ) { dash = r.markDash; gap = r.markGap; }
			}
			if ( gap > 0 && warning[ i ] ) { dash = period * 0.75f; gap = period * 0.25f; }
		}
		else if ( slot < slots - 2 )
		{
			const int lane = (slot - 2) / 2 + 1;
			offset = (slot & 1 ? -1.0f : 1.0f) * lane * r.width / (lanes * 2);
			dash = r.markDash;
			gap = r.markGap;
		}
		else
		{
			colour = edgeColour;
			width = r.markEdgeWidth;
			offset = (slot == slots - 2 ? 1.0f : -1.0f) * (half - r.markEdgeInset - r.markEdgeWidth * 0.5f);
			bLine = bLine && r.markEdges;
		}
		return bLine;
	};

	// each piece's stretch drawn (0 to 1 along it), by line. Where the road bends tighter than a line's offset towards its
	// side, the line runs backwards there and its two sides cross; the loop beyond the crossing is left out (the nearest
	// crossing within 100 m either side of the bend), so the line turns a corner as the carriageway's inside edge does,
	// or without a crossing (a road ending in the bend) just the backward stretch
	std::vector<float> keepFrom( (size_t)slots * n, 0.0f ), keepTo( (size_t)slots * n, 1.0f );
	{
		std::vector<float> ax( n ), az( n ), bx( n ), bz( n ), off( n, 0.0f );
		std::vector<char> fold( n, 0 );
		auto crossing = [&]( int j, int k, float& u, float& v )
		{
			const float rx = bx[j] - ax[j], rz = bz[j] - az[j];
			const float sx = bx[k] - ax[k], sz = bz[k] - az[k];
			const float den = rx * sz - rz * sx;
			if ( fabsf( den ) < 0.000001f ) return false;
			const float qx = ax[k] - ax[j], qz = az[k] - az[j];
			u = (qx * sz - qz * sx) / den;
			v = (qx * rz - qz * rx) / den;
			return u >= 0 && u <= 1 && v >= 0 && v <= 1;
		};
		for ( int slot = 0; slot < slots; slot++ )
		{
			for ( int i = 0; i < n - 1; i++ )
			{
				float width, dash, gap;
				const float* colour;
				lineAt( i, slot, off[i], width, dash, gap, colour );
				lineXZ( i, off[i], &ax[i], &az[i] );
				lineXZ( i + 1, off[i], &bx[i], &bz[i] );
			}
			for ( int i = 1; i < n - 1; i++ )
			{
				float turn = atan2f( c[i+1].z - c[i].z, c[i+1].x - c[i].x ) - atan2f( c[i].z - c[i-1].z, c[i].x - c[i-1].x );
				if ( turn > 3.14159265f ) turn -= 6.2831853f;
				if ( turn < -3.14159265f ) turn += 6.2831853f;
				fold[i] = off[i] * turn > (c[i+1].s - c[i-1].s) * 0.5f;
			}
			float* from = &keepFrom[ (size_t)slot * n ];
			float* to = &keepTo[ (size_t)slot * n ];
			for ( int b0 = 1; b0 < n - 1; b0++ )
			{
				if ( !fold[ b0 ] ) continue;
				int b1 = b0;
				while ( b1 + 1 < n - 1 && fold[ b1 + 1 ] ) b1++;
				int jCut = -1, kCut = -1;
				float uCut = 0, vCut = 0;
				for ( int j = b0 - 1; j >= 0 && c[ b0 ].s - c[ j ].s < 3937.0f && jCut < 0; j-- )
				{
					for ( int k = std::max( b1, j + 2 ); k < n - 1 && c[ k + 1 ].s - c[ b1 ].s < 3937.0f; k++ )
					{
						float u, v;
						if ( !crossing( j, k, u, v ) ) continue;
						jCut = j; kCut = k; uCut = u; vCut = v;
						break;
					}
				}
				if ( jCut >= 0 )
				{
					to[ jCut ] = std::min( to[ jCut ], uCut );
					for ( int i = jCut + 1; i < kCut; i++ ) { from[ i ] = 1.0f; to[ i ] = 0.0f; }
					from[ kCut ] = std::max( from[ kCut ], vCut );
				}
				else
				{
					for ( int i = b0; i < b1; i++ ) { from[ i ] = 1.0f; to[ i ] = 0.0f; }
				}
				b0 = b1;
			}
		}
	}

	// each line's length, then its dash pattern's start: in step with a road earlier in the list joined to this one end to
	// end (the same dash and gap), running the same way (its end on this one's start, or this one's end on its start) or
	// meeting it head on (a dash pattern is the same both ways about the middle of a dash: dash - q continues q backwards)
	std::vector<float> lineLength( slots, 0.0f ), phase( slots, 0.0f );
	for ( int i = 0; i < n - 1; i++ )
	{
		for ( int slot = 0; slot < slots; slot++ )
		{
			float offset, width, dash, gap;
			const float* colour;
			lineAt( i, slot, offset, width, dash, gap, colour );
			float ax, az;
			lineXZ( i, offset, &ax, &az );
			float bx, bz;
			lineXZ( i + 1, offset, &bx, &bz );
			const float kept = keepTo[ (size_t)slot * n + i ] - keepFrom[ (size_t)slot * n + i ];
			lineLength[ slot ] += sqrtf( (bx - ax) * (bx - ax) + (bz - az) * (bz - az) ) * std::max( 0.0f, kept );
		}
	}
	if ( !s.closed && period > 0 )
	{
		const int ends[2] = { 0, (int)s.nodes.size() - 1 };
		bool bInStep = false;
		for ( int e = 0; e < 2 && !bInStep; e++ )
		{
			const int junction = s.nodes[ ends[ e ] ].junction;
			if ( !junction ) continue;
			for ( int sj = 0; sj < si && !bInStep; sj++ )
			{
				const sSpline& o = g_Splines[ sj ];
				if ( o.kind != SPLINE_KIND_ROAD || o.closed || o.nodes.size() < 2 ) continue;
				auto it = g_SplineMarkings.find( o.id );
				if ( it == g_SplineMarkings.end() || it->second.startPhase.empty() ) continue;
				const sSplineMarkings& other = it->second;
				if ( other.dash != r.markDash || other.gap != r.markGap ) continue;
				const int otherEnd = o.nodes.front().junction == junction ? 0 : o.nodes.back().junction == junction ? 1 : -1;
				if ( otherEnd < 0 ) continue;
				const bool bSameWay = (e == 0) == (otherEnd == 1);
				const int otherSlots = (int)other.startPhase.size();
				for ( int slot = 0; slot < slots; slot++ )
				{
					// the same line on the other road, its sides swapped when the two meet head on; the lane lines only
					// when both have as many lanes
					int otherSlot = -1;
					if ( slot < 2 ) otherSlot = slot;
					else if ( slot >= slots - 2 ) otherSlot = otherSlots - (slots - slot);
					else if ( other.lanes == lanes ) otherSlot = slot;
					if ( otherSlot < 0 ) continue;
					if ( !bSameWay ) otherSlot ^= 1;
					if ( otherSlot >= otherSlots ) continue;
					const float q = other.startPhase[ otherSlot ] + (otherEnd == 1 ? other.length[ otherSlot ] : 0.0f);
					float start = bSameWay ? q : r.markDash - q;
					if ( e == 1 ) start -= lineLength[ slot ];
					start = fmodf( start, period );
					if ( start < 0 ) start += period;
					phase[ slot ] = start;
				}
				bInStep = true;
			}
		}
	}
	marks.lanes = lanes;
	marks.dash = r.markDash;
	marks.gap = r.markGap;
	marks.startPhase = phase;
	marks.length = lineLength;

	for ( int i = 0; i < n - 1; i++ )
	{
		for ( int slot = 0; slot < slots; slot++ )
		{
			float offset, width, dash, gap;
			const float* colour;
			bool bLine = lineAt( i, slot, offset, width, dash, gap, colour );
			float ax, az;
			lineXZ( i, offset, &ax, &az );
			float bx, bz;
			lineXZ( i + 1, offset, &bx, &bz );
			const float length = sqrtf( (bx - ax) * (bx - ax) + (bz - az) * (bz - az) );
			const float k0 = keepFrom[ (size_t)slot * n + i ], k1 = keepTo[ (size_t)slot * n + i ];
			if ( bLine && k1 > k0 )
			{
				// a point's place: 2 on an earlier road (no line), 1 on another road with At Junctions set, 0 neither. A
				// piece whose ends differ crosses a road's edge: cut into eighths, each by its own middle, so the line
				// changes within about 20 cm of the edge rather than up to half a piece past it. An edge line ends where a
				// kerbed corner starts to turn (within its Corner Radius of the other carriageway), not out in the
				// junction's mouth past the kerb
				const bool bEdge = slot >= slots - 2;
				const int edgeSide = slot == slots - 2 ? SPLINE_PAVE_LEFT : SPLINE_PAVE_RIGHT;
				const float ownRadius = bEdge && (spline_segpave( s, seg[ i ] ) & edgeSide) ? std::max( 0.0f, r.paveRadius ) : 0.0f;
				int iWhy = 0, iWhich = -1; // the last place's rule (1 on an earlier road, 2 on another road, 3 at an earlier road's
				// kerbed corner, 4 at another's) and road, for SPLINE_MARKDUMP
				auto place = [&]( float x, float z )
				{
					iWhy = 0; iWhich = -1;
					if ( spline_oncarriageway( avoid, x, z, 0.0f, &iWhich ) ) { iWhy = 1; return 2; }
					if ( !others.empty() && spline_oncarriageway( others, x, z, 20.0f, &iWhich ) ) { iWhy = 2; return 1; }
					if ( bEdge && spline_nearcorner( avoid, x, z, ownRadius, 0.0f, &iWhich ) ) { iWhy = 3; return 2; }
					if ( bEdge && !others.empty() && spline_nearcorner( others, x, z, ownRadius, 20.0f, &iWhich ) ) { iWhy = 4; return 1; }
					return 0;
				};
				const int parts = place( ax + (bx - ax) * k0, az + (bz - az) * k0 ) == place( ax + (bx - ax) * k1, az + (bz - az) * k1 ) ? 1 : 8;
				for ( int part = 0; part < parts; part++ )
				{
					const float t0 = k0 + (k1 - k0) * part / parts, t1 = k0 + (k1 - k0) * (part + 1) / parts;
					const float px0 = ax + (bx - ax) * t0, pz0 = az + (bz - az) * t0;
					const float px1 = ax + (bx - ax) * t1, pz1 = az + (bz - az) * t1;
					const int at = place( (px0 + px1) * 0.5f, (pz0 + pz1) * 0.5f );
					float partDash = dash, partGap = gap;
					if ( at != 0 && bEdge && g_pSplineMarkWhy )
						fprintf( g_pSplineMarkWhy, "X %d %d %.1f %.1f %.1f %.1f %d %d %d\n", si, slot == slots - 2 ? -1 : 1, px0, pz0, px1, pz1, at, iWhy, iWhich );
					if ( at == 2 ) continue;
					if ( at == 1 )
					{
						// stopped, or the centre and edges across it as guide dashes
						if ( r.markJunctions == SPLINE_MARKJUNCTION_STOP || (slot >= 2 && slot < slots - 2) ) continue;
						partDash = 19.7f;
						partGap = 19.7f;
					}
					GGTerrain::GGTerrainMarking piece;
					piece.ax = px0; piece.az = pz0; piece.bx = px1; piece.bz = pz1;
					piece.halfWidth = width * 0.5f;
					piece.dash = partDash;
					piece.gap = partGap;
					piece.phase = phase[ slot ] + length * (t0 - k0);
					piece.r = colour[0]; piece.g = colour[1]; piece.b = colour[2];
					piece.wear = r.markWear;
					out.push_back( piece );
					marks.side.push_back( (signed char)(bEdge ? (slot == slots - 2 ? -1 : 1) : 0) );
					pBounds[0] = std::min( pBounds[0], std::min( px0, px1 ) - width );
					pBounds[1] = std::min( pBounds[1], std::min( pz0, pz1 ) - width );
					pBounds[2] = std::max( pBounds[2], std::max( px0, px1 ) + width );
					pBounds[3] = std::max( pBounds[3], std::max( pz0, pz1 ) + width );
				}
			}
			phase[ slot ] += length * std::max( 0.0f, k1 - k0 );
		}
	}

	// where an end of it and an earlier road's make a corner, the edge line on the corner's outside carried on round it to
	// that road's, about the ends as the ground and the kerb are
	for ( int e = 0; e < 2 && r.markEdges; e++ )
	{
		int f = 0;
		const int sj = spline_cornerend( si, e, &f );
		if ( sj < 0 || sj > si || !g_Splines[ sj ].road.markEdges ) continue;
		const sSplineRoad& ro = g_Splines[ sj ].road;
		std::vector<sSplinePoint> line;
		spline_sample( g_Splines[ sj ], 100.0f, line );
		if ( line.size() < 2 ) continue;
		const sSplinePoint& end = f ? line.back() : line.front();
		const sSplinePoint& next = f ? line[ line.size() - 2 ] : line[ 1 ];
		const sRoadSample& at = c[ e ? n - 1 : 0 ];
		const sRoadSample& before = c[ e ? n - 2 : 1 ];
		float outX = at.x - before.x, outZ = at.z - before.z, awayX = next.x - end.x, awayZ = next.z - end.z;
		const float lo = sqrtf( outX * outX + outZ * outZ ), la = sqrtf( awayX * awayX + awayZ * awayZ );
		if ( lo <= 0 || la <= 0 ) continue;
		outX /= lo; outZ /= lo; awayX /= la; awayZ /= la;
		const float turn = acosf( std::min( 1.0f, std::max( -1.0f, outX * awayX + outZ * awayZ ) ) );
		if ( turn < 0.2f || turn > 2.8f ) continue;
		const float side = awayZ * outX - awayX * outZ > 0 ? -1.0f : 1.0f; // of the way out, 1 its left
		float offset, width, dash, gap;
		const float* colour;
		if ( !lineAt( e ? n - 2 : 0, slots - 2, offset, width, dash, gap, colour ) ) continue;
		const float to = ro.width * 0.5f - ro.markEdgeInset - ro.markEdgeWidth * 0.5f;
		const int steps = std::max( 2, (int)ceilf( turn / 0.0698f ) );
		float px = 0, pz = 0;
		for ( int q = 0; q <= steps; q++ )
		{
			const float a = turn * q / steps, radius = offset + (to - offset) * q / steps;
			const float x = at.x + (-outZ * side * cosf( a ) + outX * sinf( a )) * radius, z = at.z + (outX * side * cosf( a ) + outZ * sinf( a )) * radius;
			if ( q > 0 )
			{
				GGTerrain::GGTerrainMarking piece;
				piece.ax = px; piece.az = pz; piece.bx = x; piece.bz = z;
				piece.halfWidth = width * 0.5f;
				piece.dash = piece.gap = 0;
				piece.phase = 0;
				piece.r = colour[0]; piece.g = colour[1]; piece.b = colour[2];
				piece.wear = r.markWear;
				out.push_back( piece );
				marks.side.push_back( (side > 0) == (e == 1) ? -1 : 1 );
				pBounds[0] = std::min( pBounds[0], std::min( px, x ) - width );
				pBounds[1] = std::min( pBounds[1], std::min( pz, z ) - width );
				pBounds[2] = std::max( pBounds[2], std::max( px, x ) + width );
				pBounds[3] = std::max( pBounds[3], std::max( pz, z ) + width );
			}
			px = x; pz = z;
		}
	}
}

static uint64_t g_SplineMarkingsApplied = 0, g_SplineMarkingsPending = 0;
static int g_iSplineMarkingsStill = 0;

// gives the roads' markings to the terrain when they change (a road's shape, width or markings, or an earlier road's,
// which cuts its lines), the pages under what changed made again. A quarter second after the last change, so dragging a
// node doesn't remake the pages every frame; called every frame in the editor and in game
void spline_updatemarkings( void )
{
	if ( !GGTerrain::GGTerrain_IsReady() ) return;
	std::vector<uint64_t> signatures( g_Splines.size(), 0 );
	uint64_t earlier = 0xcbf29ce484222325ULL, total = earlier;
	std::unordered_map<int, int> meet; // how many roads' nodes each junction has: two ends alone make a corner (spline_cornerend)
	for ( const sSpline& s : g_Splines ) if ( s.kind == SPLINE_KIND_ROAD ) for ( const sSplineNode& node : s.nodes ) if ( node.junction ) meet[ node.junction ]++;
	for ( size_t si = 0; si < g_Splines.size(); si++ )
	{
		const sSpline& s = g_Splines[ si ];
		if ( s.kind != SPLINE_KIND_ROAD ) continue;
		uint64_t shape = spline_markingshape( s );
		// its kerbs: an edge line ends where a kerbed corner turns (spline_nearcorner)
		const int kerbSides = spline_pavesides( s );
		shape = spline_hashmix( shape, &kerbSides, sizeof(kerbSides) );
		if ( kerbSides )
		{
			shape = spline_hashmix( shape, &s.road.paveRadius, sizeof(s.road.paveRadius) );
			for ( const sSplineNode& node : s.nodes ) shape = spline_hashmix( shape, &node.segPave, sizeof(node.segPave) );
		}
		uint64_t h = spline_hashmix( earlier, &shape, sizeof(shape) );
		h = spline_hashmix( h, &s.road.markCentre, SPLINE_MARK_BYTES );
		for ( const sSplineNode& node : s.nodes ) h = spline_hashmix( h, &node.segMark, sizeof(node.segMark) );
		h = spline_hashmix( h, &s.bakeCount, sizeof(s.bakeCount) );
		h = spline_hashmix( h, &s.bakedSignature, sizeof(s.bakedSignature) );
		const int ends[3] = { s.nodes.empty() ? 0 : meet[ s.nodes.front().junction ], s.nodes.empty() ? 0 : meet[ s.nodes.back().junction ], g_iSplineRoundEnds };
		h = spline_hashmix( h, ends, sizeof(ends) );
		signatures[ si ] = h ? h : 1;
		earlier = spline_hashmix( earlier, &shape, sizeof(shape) );
		earlier = spline_hashmix( earlier, &s.road.markCentre, SPLINE_MARK_BYTES );
		total = spline_hashmix( total, &s.id, sizeof(s.id) );
		total = spline_hashmix( total, &signatures[ si ], sizeof(signatures[ si ]) );
	}
	if ( total == g_SplineMarkingsApplied ) return;
	if ( total != g_SplineMarkingsPending )
	{
		g_SplineMarkingsPending = total;
		g_iSplineMarkingsStill = 0;
		if ( g_SplineMarkingsApplied != 0 ) return;
	}
	if ( g_SplineMarkingsApplied != 0 && ++g_iSplineMarkingsStill < 15 ) return;

	// the roads that changed made again; the pages under what they had and have now
	std::vector<float> dirty;
	auto addDirty = [&dirty]( const float* b ) { if ( b[0] <= b[2] ) dirty.insert( dirty.end(), b, b + 4 ); };
	std::unordered_set<int> live;
	for ( size_t si = 0; si < g_Splines.size(); si++ )
	{
		const sSpline& s = g_Splines[ si ];
		if ( s.kind != SPLINE_KIND_ROAD ) continue;
		live.insert( s.id );
		sSplineMarkings& marks = g_SplineMarkings[ s.id ];
		if ( marks.signature == signatures[ si ] ) continue;
		addDirty( marks.bounds );
		marks.pieces.clear();
		spline_markings( (int)si, marks );
		marks.signature = signatures[ si ];
		addDirty( marks.bounds );
	}
	for ( auto it = g_SplineMarkings.begin(); it != g_SplineMarkings.end(); )
	{
		if ( live.count( it->first ) ) { ++it; continue; }
		addDirty( it->second.bounds );
		it = g_SplineMarkings.erase( it );
	}
	std::vector<GGTerrain::GGTerrainMarking> all;
	for ( const sSpline& s : g_Splines )
	{
		auto it = g_SplineMarkings.find( s.id );
		if ( s.kind == SPLINE_KIND_ROAD && it != g_SplineMarkings.end() ) all.insert( all.end(), it->second.pieces.begin(), it->second.pieces.end() );
	}
	GGTerrain::GGTerrain_SetMarkings( all.data(), (uint32_t)all.size() );
	for ( size_t k = 0; k + 3 < dirty.size(); k += 4 ) GGTerrain::GGTerrain_InvalidateRegion( dirty[k], dirty[k+1], dirty[k+2], dirty[k+3], GGTERRAIN_INVALIDATE_TEXTURES );
	g_SplineMarkingsApplied = total;
}

//
// Pavements
//

// A road's pavements (Pavement): kerbed walks along its sides, from the kerb out to their width, made as meshes a chunk of
// the map each (WickedCall_CreateCodeMesh) with a tile entity's textures. Where roads meet their carriageways are one
// outline, its corners (where two kerbs meet) turned on the Corner Radius (each road's distance from its carriageway,
// joined as distance fields join with a rounded edge), so pavements never overlap: a point's pavement is the road's whose
// carriageway is nearest, a diagonal seam where two pavements meet at a corner; beside a road without one on that side a
// pavement runs round the corner's curve and stops; at a free end (no other road there) it stops square. The fields are
// sampled on a half metre grid and each grid triangle is cut along those lines (linear across it), so the kerb, the back
// and the seams follow them closely. The tiles run along the kerb and out from it: along by the road's smoothed lines
// across it, turning round a corner from one road's to the other's, so alike pavements meet without a seam; the kerb's
// face drops to the road, the back and a stop to the ground. Built again where a road changes, in the editor and in game

#define SPLINE_PAVE_STEP 20.0f // the grid (about half a metre)
#define SPLINE_PAVE_CELLS 100 // a chunk's side in grid steps (2000 units, about 51 m)
#define SPLINE_PAVE_BLOCK 10 // the cells skipped together where no pavement can be
#define SPLINE_PAVE_FALL 0.02f // a pavement rises this much per unit out from the kerb (it falls 2% to the road)
#define SPLINE_PAVE_BLEND 40.0f // the road surfaces near a point blended by their distance over about this (1 m)
#define SPLINE_PAVE_KERB 1 // the edges a cut makes: the kerb (a face down to the road)
#define SPLINE_PAVE_BACK 2 // the back (a face down to the ground)
#define SPLINE_PAVE_END 3 // a stop beside another road, or the side of a road without one (a face down to the ground)
#define SPLINE_PAVE_SEAM 4 // another pavement beyond (no face)

// a road as the pavements' build sees it: its centre line about a metre apart, the length along it, its normals (to the
// right, smoothed along it), along each kerb there (0 left, 1 right) and the road's surface at each edge
struct sSplinePaveRoad
{
	int si = -1;
	float halfWidth = 0, radius = 0, width = 0, kerb = 0, tile = 39.37f;
	int sides = 0; // SPLINE_PAVE_* bits, with a width
	int material = -1; // into the build's materials
	bool bClosed = false;
	bool bFreeEnd[2] = { false, false }; // its start and end are open and away from other roads: its pavements stop there
	bool bRoundEnd[2] = { false, false }; // its start and end meet one other road's end at an angle: its carriageway is round there (a corner of two ends)
	float period[2] = { 0, 0 }; // a closed road's length along each kerb (a whole number of tiles), else 0
	std::vector<float> x, z, s, nx, nz;
	std::vector<float> kerbS[2], kerbH[2];
	std::vector<uint8_t> sampleSides; // the sides paved at each sample (its segment's)
	std::vector<int> sampleSeg; // and its segment
	std::vector<uint8_t> segSides; // each segment's paved sides
	std::vector<float> nodeS; // each segment's start along the line, and the line's end
	float bounds[4];
};

// a point by one road: its distance from the carriageway (negative inside), across from the centre line (negative to the
// left), and the road's surface at the nearer edge
struct sSplinePaveNear
{
	float d = FLT_MAX, lateral = 0, h = 0;
	float along = 0; // along the centre line
	int k = -1; // the nearest piece
	float gx = 0, gz = 0; // the way its distance grows: away from the nearest point of the centre line
};

// a corner where two roads' kerbs meet, walked from one road's kerb round its curve onto the other's. A kerb is walked
// with its pavement on the same hand everywhere (the left kerb along the road, the right against it), and the tiles' length
// along a kerb is taken along the walk, so round a block's kerbs they run one way. Round the corner the tiles turn from
// the one road's to the other's; where the two pavements are alike the other's are moved a whole number of tiles to carry
// on from the first's (the curve stretched by under half a tile), so the pattern runs on without a seam
struct sSplinePaveCorner
{
	int from = -1, to = -1; // the roads, their places in the build's list
	int fromSide = 0, toSide = 0;
	float x = 0, z = 0; // its middle
	float r = 0; // the radius its kerb turns on
	float uFrom = 0, uTo = 0; // each road's length along the walk where its kerb meets the curve
	float offset = 0; // added to the to road's length along the walk, it carries on from the from road's
	bool bRound = true; // its kerb turns enough to be rounded (not two roads end to end, nor the outside of a corner of two ends)
	float alongside = 0; // how far its roads run side by side (its kerb turning back on itself, a fork's nose), 0 to 1
};

// the corner of two roads, each on the side given, nearest a point (none past a few radii): where the outline's
// distance is rounded and the tiles turn; none on the far side of a road another ends in
static const sSplinePaveCorner* spline_pavecornerat( const sSplinePaveCorner* const* pList, size_t count, int a, int sideA, int b, int sideB, float px, float pz, float reach )
{
	const sSplinePaveCorner* pFound = nullptr;
	float best = FLT_MAX;
	for ( size_t i = 0; i < count; i++ )
	{
		const sSplinePaveCorner* pc = pList[i];
		const bool bFrom = pc->from == a && pc->fromSide == sideA && pc->to == b && pc->toSide == sideB;
		const bool bTo = pc->to == a && pc->toSide == sideA && pc->from == b && pc->fromSide == sideB;
		if ( !bFrom && !bTo ) continue;
		const float dist = sqrtf( (pc->x - px) * (pc->x - px) + (pc->z - pz) * (pc->z - pz) );
		if ( dist < best && dist < pc->r * 4.0f + reach * 2.0f ) { best = dist; pFound = pc; }
	}
	return pFound;
}

// a corner of a cut piece of a grid triangle (its weights of the triangle's corners), and how the edge from it to the next
// was made (0 the triangle's own, else SPLINE_PAVE_*)
struct sSplinePaveCut
{
	float b[3];
	int edge;
};

struct sSplinePaveBuilt
{
	uint64_t signature = 0;
	float bounds[4] = { 1e30f, 1e30f, -1e30f, -1e30f };
};
static std::unordered_map<int, sSplinePaveBuilt> g_SplinePaveBuilt; // by spline id: what its pavements were last built for
// GG: a fill's pavements and fill tiled as one pattern, on the fill's own grid (harness SET_FILLGRID; 0 as before: each
// pavement's tiles along its kerb, the fill's square to the world, so the two met out of line at the pavement's back)
static int g_iSplineFillGrid = 1;
// a chunk of the pavements: its object, its triangles (x y z of each corner, for its collision) and its body while a game's
// physics runs (ODECreateStaticTriangleMeshData, ground to the player, rays and contacts), 0 none
struct sSplinePaveChunk
{
	uint64_t object = 0;
	std::vector<float> triangles;
	int body = 0;
};
static std::unordered_map<int64_t, sSplinePaveChunk> g_SplinePaveChunks;
static bool g_bSplinePaveBodies = false; // bodies were made in this physics session
#define SPLINE_PAVE_MATERIAL 1 // the bodies' material: stone (footsteps, impacts)
static std::unordered_map<std::string, uint64_t> g_SplinePaveMaterials; // made once for each set of textures
static uint64_t g_SplinePaveApplied = 0, g_SplinePavePending = 0;
static int g_iSplinePaveStill = 0;
// the pavement chunks built again since the road layers' entities were last set on them (spline_editorliftplaced)
static std::unordered_set<int64_t> g_SplinePaveLift;
// harness SPLINE_PAVEDUMP: every pavement built again, each top triangle within a rectangle written to a file (its road,
// material, corners and tile coordinates)
static FILE* g_pSplinePaveDump = nullptr;
static float g_fSplinePaveDumpRect[4] = { 0, 0, 0, 0 };

// a road's length along its samples, its normals and kerbs. The normals are its direction averaged along it over a few
// metres (a Gaussian, the road carried on straight past an open end), so the lines across it from samples either side
// of a bend or a node's kink don't meet within its pavements: the tiles' lengths along it are taken along those lines
// (spline_pavesweep), smooth round a bend where the nearest piece of its line jumps. A closed road's kerbs are stretched
// to a whole number of tiles, so its tiles meet where it closes
static void spline_paveroadkerbs( sSplinePaveRoad& pr )
{
	const int n = (int)pr.x.size();
	const int pieces = n - 1;
	pr.s.assign( n, 0.0f );
	pr.nx.assign( n, 0.0f );
	pr.nz.assign( n, 0.0f );
	for ( int side = 0; side < 2; side++ )
	{
		pr.kerbS[side].assign( n, 0.0f );
		pr.kerbH[side].assign( n, 0.0f );
		pr.period[side] = 0;
	}
	if ( pieces < 1 ) return;
	std::vector<float> pdx( pieces ), pdz( pieces ), plen( pieces );
	for ( int k = 0; k < pieces; k++ )
	{
		const float dx = pr.x[k+1] - pr.x[k], dz = pr.z[k+1] - pr.z[k];
		plen[k] = sqrtf( dx * dx + dz * dz );
		pdx[k] = plen[k] > 0 ? dx / plen[k] : 0.0f;
		pdz[k] = plen[k] > 0 ? dz / plen[k] : 0.0f;
		pr.s[k+1] = pr.s[k] + plen[k];
	}
	const bool bLoop = pr.bClosed && pieces > 2;
	const float sigma = std::min( SPLINE_UNITS_PER_M * 4.0f, std::max( SPLINE_UNITS_PER_M, (pr.halfWidth + pr.width) * 0.5f ) );
	for ( int i = 0; i < n; i++ )
	{
		// the pieces after the sample and before it, weighted by their middles' distance from it
		float tx = 0, tz = 0;
		for ( int dir = 1; dir >= -1; dir -= 2 )
		{
			float dist = 0;
			int k = dir > 0 ? i : i - 1;
			bool bOffEnd = false;
			for ( int step = 0; step < (bLoop ? pieces / 2 : pieces); step++ )
			{
				if ( k < 0 || k >= pieces )
				{
					if ( !bLoop ) { bOffEnd = true; break; }
					k = (k + pieces) % pieces;
				}
				const float mid = dist + plen[k] * 0.5f;
				if ( mid > sigma * 3.0f ) break;
				const float w = expf( -0.5f * (mid / sigma) * (mid / sigma) ) * plen[k];
				tx += w * pdx[k];
				tz += w * pdz[k];
				dist += plen[k];
				k += dir;
			}
			if ( bOffEnd || (!bLoop && (k < 0 || k >= pieces)) )
			{
				// past an open end, the road carried on straight
				const int e = dir > 0 ? pieces - 1 : 0;
				const float mass = sigma * 1.2533141f * erfcf( dist / (sigma * 1.4142136f) );
				tx += mass * pdx[e];
				tz += mass * pdz[e];
			}
		}
		const float len = sqrtf( tx * tx + tz * tz );
		if ( len > 0 ) { tx /= len; tz /= len; }
		else { const int k = std::min( i, pieces - 1 ); tx = pdx[k]; tz = pdz[k]; }
		pr.nx[i] = -tz; // to the right
		pr.nz[i] = tx;
	}
	for ( int side = 0; side < 2; side++ )
	{
		const float sign = side ? 1.0f : -1.0f;
		float kx = 0, kz = 0;
		for ( int i = 0; i < n; i++ )
		{
			const float ex = pr.x[i] + pr.nx[i] * sign * pr.halfWidth, ez = pr.z[i] + pr.nz[i] * sign * pr.halfWidth;
			if ( i > 0 ) pr.kerbS[side][i] = pr.kerbS[side][i-1] + sqrtf( (ex - kx) * (ex - kx) + (ez - kz) * (ez - kz) );
			kx = ex;
			kz = ez;
			// the carriageway's surface a little in from its edge (its bake is flat across there); with no carriageway the ground
			// its bake flattened under this side's pavement, a little out from the line (the ground at the line is no road's
			// surface, and the baked line isn't kept with the level: after a load the paving read it rebuilt from the nodes)
			const float across = pr.halfWidth > 0 ? std::max( 0.0f, pr.halfWidth - 12.0f ) : std::min( 60.0f, std::max( 0.0f, g_Splines[ pr.si ].road.paveWidth ) * 0.5f );
			const float hx = pr.x[i] + pr.nx[i] * sign * across, hz = pr.z[i] + pr.nz[i] * sign * across;
			float h = 0;
			if ( !GGTerrain::GGTerrain_GetHeight( hx, hz, &h, 1, 1 ) || h != h ) h = spline_groundy( hx, hz );
			pr.kerbH[side][i] = h;
		}
		const float length = pr.kerbS[side][ n - 1 ];
		if ( bLoop && length > 0 )
		{
			pr.period[side] = std::max( 1.0f, roundf( length / pr.tile ) ) * pr.tile;
			const float scale = pr.period[side] / length;
			for ( float& ks : pr.kerbS[side] ) ks *= scale;
		}
	}
}

static void spline_paveroad( int si, sSplinePaveRoad& pr )
{
	const sSpline& s = g_Splines[ si ];
	const sSplineRoad& r = s.road;
	pr.si = si;
	pr.width = std::max( 0.0f, r.paveWidth );
	pr.sides = spline_pavesides( s );
	// the kerb is the outline: Kerb Offset in from the carriageway's edge on a road with pavements
	// no carriageway: the line is the kerb
	pr.halfWidth = r.carriageway ? std::max( SPLINE_UNITS_PER_M * 0.5f, r.width * 0.5f - (pr.sides ? r.paveInset : 0.0f) ) : 0.0f;
	pr.radius = pr.sides ? std::max( 0.0f, r.paveRadius ) : 0.0f;
	pr.kerb = std::max( 0.0f, r.paveKerb );
	pr.tile = std::max( 4.0f, r.paveTileSize );
	pr.bClosed = s.closed && s.nodes.size() > 2;
	pr.x.clear();
	pr.z.clear();
	pr.sampleSides.clear();
	pr.sampleSeg.clear();
	pr.segSides.clear();
	pr.nodeS.clear();
	const int segs = spline_segments( s );
	std::vector<int> segFirst;
	for ( int seg = 0; seg < segs; seg++ )
	{
		float ctl[8];
		spline_controls( s, seg, ctl );
		float polygon = 0;
		for ( int k = 0; k < 3; k++ ) polygon += sqrtf( (ctl[k*2+2] - ctl[k*2]) * (ctl[k*2+2] - ctl[k*2]) + (ctl[k*2+3] - ctl[k*2+1]) * (ctl[k*2+3] - ctl[k*2+1]) );
		const int steps = std::min( 4096, (int)(polygon / SPLINE_UNITS_PER_M) + 1 );
		const uint8_t sides = (uint8_t)spline_segpave( s, seg );
		pr.segSides.push_back( sides );
		segFirst.push_back( (int)pr.x.size() );
		for ( int k = 0; k < steps; k++ )
		{
			float px, pz;
			spline_point( s, seg, (float)k / steps, &px, &pz );
			pr.x.push_back( px );
			pr.z.push_back( pz );
			pr.sampleSides.push_back( sides );
			pr.sampleSeg.push_back( seg );
		}
	}
	if ( segs > 0 )
	{
		float px, pz;
		spline_point( s, segs - 1, 1.0f, &px, &pz );
		pr.x.push_back( px );
		pr.z.push_back( pz );
		pr.sampleSides.push_back( pr.sampleSides.back() );
		pr.sampleSeg.push_back( segs - 1 );
	}
	spline_paveroadkerbs( pr );
	const int n = (int)pr.x.size();
	for ( int first : segFirst ) pr.nodeS.push_back( pr.s[ first ] );
	if ( n > 0 ) pr.nodeS.push_back( pr.s[ n - 1 ] );
	spline_bounds( s, pr.halfWidth, pr.bounds );
}

// the pieces of a road's centre line near a rectangle (within reach of it)
static void spline_pavesegments( const sSplinePaveRoad& pr, const float* pRect, float reach, std::vector<int>& out )
{
	out.clear();
	for ( int k = 0; k + 1 < (int)pr.x.size(); k++ )
	{
		if ( std::max( pr.x[k], pr.x[k+1] ) + reach < pRect[0] || std::min( pr.x[k], pr.x[k+1] ) - reach > pRect[2] ) continue;
		if ( std::max( pr.z[k], pr.z[k+1] ) + reach < pRect[1] || std::min( pr.z[k], pr.z[k+1] ) - reach > pRect[3] ) continue;
		out.push_back( k );
	}
}

// harness SPLINE_ROUNDENDS 0: two road ends meeting at an angle end square as before, the corner between them left out
int g_iSplineRoundEnds = 1;

// a point by one road, from the pieces of its centre line given; an open end's carriageway ends square, or round where it
// makes a corner with one other road's end
static void spline_pavenear( const sSplinePaveRoad& pr, const std::vector<int>& segs, float px, float pz, sSplinePaveNear& out )
{
	out = sSplinePaveNear();
	float best2 = FLT_MAX, bt = 0;
	int bk = -1;
	for ( int k : segs )
	{
		const float dx = pr.x[k+1] - pr.x[k], dz = pr.z[k+1] - pr.z[k];
		const float len2 = dx * dx + dz * dz;
		const float t = len2 > 0 ? ((px - pr.x[k]) * dx + (pz - pr.z[k]) * dz) / len2 : 0;
		const float tc = std::min( 1.0f, std::max( 0.0f, t ) );
		const float qx = pr.x[k] + dx * tc - px, qz = pr.z[k] + dz * tc - pz;
		const float d2 = qx * qx + qz * qz;
		if ( d2 < best2 ) { best2 = d2; bk = k; bt = t; }
	}
	if ( bk < 0 ) return;
	const int n = (int)pr.x.size();
	const float dx = pr.x[bk+1] - pr.x[bk], dz = pr.z[bk+1] - pr.z[bk];
	const float len = sqrtf( dx * dx + dz * dz );
	const float tc = std::min( 1.0f, std::max( 0.0f, bt ) );
	const float cross = dx * (pz - pr.z[bk]) - dz * (px - pr.x[bk]);
	const float sign = cross >= 0 ? 1.0f : -1.0f;
	out.d = sqrtf( best2 ) - pr.halfWidth;
	if ( best2 > 0.0001f )
	{
		const float dist = sqrtf( best2 );
		out.gx = (px - (pr.x[bk] + dx * tc)) / dist;
		out.gz = (pz - (pr.z[bk] + dz * tc)) / dist;
	}
	out.lateral = sign * sqrtf( best2 );
	const bool bBefore = !pr.bClosed && bk == 0 && bt < 0;
	const bool bAfter = !pr.bClosed && bk == n - 2 && bt > 1;
	if ( (bBefore || bAfter) && len > 0 )
	{
		// past the end: out along the road and across from its line, as a box's corner; just past a free end, as if the
		// road went on (its pavements stop at the end, the kerbs along its sides straight to it)
		const float along = bBefore ? -bt * len : (bt - 1.0f) * len;
		const float across = fabsf( cross ) / len;
		const float ax = across - pr.halfWidth;
		// a corner of two ends: both round about the node, as a bend's line is, the two parted down the middle of the corner
		// (each a hair farther the farther past its end)
		if ( pr.bRoundEnd[ bBefore ? 0 : 1 ] ) out.d += along * 0.01f;
		else
		{
			if ( pr.bFreeEnd[ bBefore ? 0 : 1 ] && along <= SPLINE_PAVE_STEP * 2.0f ) out.d = ax;
			else out.d = sqrtf( std::max( ax, 0.0f ) * std::max( ax, 0.0f ) + along * along ) + std::min( std::max( ax, along ), 0.0f );
			out.lateral = sign * across;
		}
	}
	out.along = pr.s[ bk ] + len * bt;
	out.k = bk;
	const int side = sign > 0 ? 1 : 0;
	out.h = pr.kerbH[side][bk] + (pr.kerbH[side][bk+1] - pr.kerbH[side][bk]) * tc;
}

// where a point is along a road by the lines across it (each sample's normal, interpolated between them): the piece and
// how far along it (past 0 or 1 beyond an open end), from the nearest piece; where two lines meet (past a tight bend's
// pavements) the nearer
static float spline_pavesweept( const sSplinePaveRoad& pr, int k, float px, float pz )
{
	// the line across at t passes through the point: (a - t e) x (n0 + t f) = 0
	const float ax = px - pr.x[k], az = pz - pr.z[k];
	const float ex = pr.x[k+1] - pr.x[k], ez = pr.z[k+1] - pr.z[k];
	const float n0x = pr.nx[k], n0z = pr.nz[k];
	const float fx = pr.nx[k+1] - n0x, fz = pr.nz[k+1] - n0z;
	const float c0 = ax * n0z - az * n0x;
	const float c1 = (ax * fz - az * fx) - (ex * n0z - ez * n0x);
	const float c2 = -(ex * fz - ez * fx);
	float roots[2];
	int count = 0;
	if ( fabsf( c2 ) <= fabsf( c1 ) * 1e-4f )
	{
		if ( c1 != 0 ) roots[ count++ ] = -c0 / c1;
	}
	else
	{
		const float disc = c1 * c1 - 4.0f * c2 * c0;
		if ( disc < 0 ) roots[ count++ ] = -c1 / (2.0f * c2);
		else
		{
			const float q = -0.5f * (c1 + (c1 >= 0 ? sqrtf( disc ) : -sqrtf( disc )));
			roots[ count++ ] = q / c2;
			if ( q != 0 ) roots[ count++ ] = c0 / q;
		}
	}
	if ( count == 0 ) return 0.5f;
	// the root in the piece (of two the nearer the line), else the nearest the piece
	float best = roots[0], bestOut = FLT_MAX, bestDist = FLT_MAX;
	for ( int j = 0; j < count; j++ )
	{
		const float t = roots[j];
		const float out = t < 0 ? -t : (t > 1 ? t - 1 : 0);
		const float qx = px - (pr.x[k] + ex * t), qz = pz - (pr.z[k] + ez * t);
		const float dist = qx * qx + qz * qz;
		if ( out < bestOut || (out == bestOut && dist < bestDist) ) { best = t; bestOut = out; bestDist = dist; }
	}
	return best;
}

static void spline_pavesweep( const sSplinePaveRoad& pr, int k, float px, float pz, int* pPiece, float* pT )
{
	const int pieces = (int)pr.x.size() - 1;
	const bool bLoop = pr.bClosed && pieces > 2;
	float t = 0.5f;
	int last = 0;
	for ( int iter = 0; iter < 64; iter++ )
	{
		t = spline_pavesweept( pr, k, px, pz );
		const int step = t < 0 ? -1 : (t > 1 ? 1 : 0);
		if ( step == 0 || step == -last ) break;
		int next = k + step;
		if ( next < 0 || next >= pieces )
		{
			if ( !bLoop ) break;
			next = (next + pieces) % pieces;
		}
		last = step;
		k = next;
	}
	// past an open end it carries on; between two pieces' lines, the nearer end
	const bool bEnd = !bLoop && ((k == 0 && t < 0) || (k == pieces - 1 && t > 1));
	if ( !bEnd ) t = std::min( 1.0f, std::max( 0.0f, t ) );
	*pPiece = k;
	*pT = t;
}

// a length along a closed road's kerb moved by whole loops to be nearest another
static float spline_pavewrap( float u, float target, float period )
{
	if ( period <= 0 ) return u;
	return u - period * roundf( (u - target) / period );
}

// two distances joined with a rounded edge of radius r (where both are within r of the outline), else the nearer; ga and
// gb the ways they grow. Where the two kerbs meet at a wider angle than square (the inside of a bend) the edge is a true
// circle of radius r tangent to both, so the pavement keeps its width round it: the square corner's formula, which takes
// the two distances as if at right angles, thinned it there (by about a quarter at a 140 degree corner) and widened it
// again past the corner. A sharper corner (a fork's nose) keeps the square corner's formula, which its tiles are fitted to
static float spline_paveround( float a, float b, float r, float gax = 0, float gaz = 0, float gbx = 0, float gbz = 0 )
{
	if ( r <= 0 ) return std::min( a, b );
	const float ua = r - a, ub = r - b;
	const float c = gax * gbx + gaz * gbz, s2 = 1.0f - c * c;
	if ( c > 0 && s2 > 0.01f )
	{
		// the point from the circle's centre as a mix of the two growth ways: inside the circle's corner where both go
		// against them
		const float alpha = (-ua + ub * c) / s2, beta = (-ub + ua * c) / s2;
		if ( alpha <= 0 && beta <= 0 ) return std::min( std::min( a, b ), r - sqrtf( std::max( 0.0f, (ua * ua + ub * ub - 2.0f * ua * ub * c) / s2 ) ) );
		return std::min( a, b );
	}
	const float pa = std::max( ua, 0.0f ), pb = std::max( ub, 0.0f );
	return std::max( r, std::min( a, b ) ) - sqrtf( pa * pa + pb * pb );
}

// the piece of a cut that the field f (at the triangle's corners) is not below 0 on; the new edge marked
static void spline_paveclip( std::vector<sSplinePaveCut>& poly, const float* f, int edge, std::vector<sSplinePaveCut>& scratch )
{
	scratch.clear();
	const size_t n = poly.size();
	for ( size_t i = 0; i < n; i++ )
	{
		const sSplinePaveCut& cur = poly[i];
		const sSplinePaveCut& next = poly[ (i + 1) % n ];
		const float fc = cur.b[0] * f[0] + cur.b[1] * f[1] + cur.b[2] * f[2];
		const float fn = next.b[0] * f[0] + next.b[1] * f[1] + next.b[2] * f[2];
		const bool bIn = fc >= 0, bNextIn = fn >= 0;
		if ( bIn ) scratch.push_back( cur );
		if ( bIn != bNextIn )
		{
			const float t = fc / (fc - fn);
			sSplinePaveCut cut;
			for ( int j = 0; j < 3; j++ ) cut.b[j] = cur.b[j] + (next.b[j] - cur.b[j]) * t;
			// leaving: on along the cut's line; entering: the rest of this corner's edge
			cut.edge = bIn ? edge : cur.edge;
			scratch.push_back( cut );
		}
	}
	poly.swap( scratch );
}

// which roads' carriageways meet (cross, join or touch), each pair by the roads' places in the list given: only there is a
// corner rounded and does a pavement run round it (two roads side by side are kept apart)
static void spline_pavemeets( const std::vector<sSplinePaveRoad>& roads, std::vector<char>& meets )
{
	const size_t n = roads.size();
	meets.assign( n * n, 0 );
	const float cell = 160.0f;
	for ( size_t a = 0; a < n; a++ )
	{
		// a's centre line in cells
		std::unordered_map<int64_t, std::vector<int>> cells;
		const sSplinePaveRoad& ra = roads[a];
		for ( int k = 0; k < (int)ra.x.size(); k++ ) cells[ ((int64_t)(int)floorf( ra.x[k] / cell ) << 32) | (uint32_t)(int)floorf( ra.z[k] / cell ) ].push_back( k );
		for ( size_t b = a + 1; b < n; b++ )
		{
			const sSplinePaveRoad& rb = roads[b];
			if ( ra.bounds[0] > rb.bounds[2] || rb.bounds[0] > ra.bounds[2] || ra.bounds[1] > rb.bounds[3] || rb.bounds[1] > ra.bounds[3] ) continue;
			const float touch = ra.halfWidth + rb.halfWidth + SPLINE_UNITS_PER_M;
			const int span = (int)ceilf( touch / cell );
			bool bMeet = false;
			for ( int k = 0; k < (int)rb.x.size() && !bMeet; k++ )
			{
				const int cx = (int)floorf( rb.x[k] / cell ), cz = (int)floorf( rb.z[k] / cell );
				for ( int dz = -span; dz <= span && !bMeet; dz++ )
				{
					for ( int dx = -span; dx <= span && !bMeet; dx++ )
					{
						auto it = cells.find( ((int64_t)(cx + dx) << 32) | (uint32_t)(cz + dz) );
						if ( it == cells.end() ) continue;
						for ( int j : it->second )
						{
							const float ex = ra.x[j] - rb.x[k], ez = ra.z[j] - rb.z[k];
							if ( ex * ex + ez * ez <= touch * touch ) { bMeet = true; break; }
						}
					}
				}
			}
			meets[ a * n + b ] = meets[ b * n + a ] = bMeet ? 1 : 0;
		}
	}
}

// the walk's direction along a road on each side (the left kerb along it, the right against it), so the pavement is on
// the same hand everywhere
#define SPLINE_PAVE_WALK( side ) ((side) ? -1.0f : 1.0f)

// where a road's kerb, walked, comes within a corner's radius of another road's carriageway (into its corner) or leaves it
struct sSplinePaveTurn
{
	int road = -1, side = 0, other = -1, otherSide = 0;
	bool bInto = false;
	float x = 0, z = 0, u = 0, tx = 0, tz = 0; // where, the length along the walk there, the walk's direction
};

// the length of a corner's rounded kerb (spline_paveround: a circle of radius r on the two roads' distances) between where
// it leaves the two kerbs, their walks turning by an angle of cosine c: a quarter circle where the kerbs meet square, and
// drawn out along the roads where they come together at a narrow angle (a fork's nose, about twice a circle's arc there)
static float spline_pavecurvelength( float r, float c )
{
	c = std::min( 0.99f, std::max( -0.995f, c ) );
	const float i1 = 1.0f / (1.0f + c), i2 = 1.0f / (1.0f - c);
	const int steps = 32;
	float sum = 0;
	for ( int i = 0; i < steps; i++ )
	{
		const float phi = -0.7853982f + 1.5707963f * (i + 0.5f) / steps;
		const float s = sinf( phi ), co = cosf( phi );
		sum += sqrtf( s * s * i1 + co * co * i2 );
	}
	return r * sum * 1.5707963f / steps;
}

// the roads' joins: which open ends are free (no other road's carriageway within a metre of the end), and the corners
// where their kerbs meet (each road's kerbs walked by each road they meet, a turn into the other's corner paired with the
// nearest turn out of it on the other road's kerb facing back)
static void spline_pavejoins( std::vector<sSplinePaveRoad>& roads, const std::vector<char>& meets, std::vector<sSplinePaveCorner>& corners )
{
	const size_t n = roads.size();
	corners.clear();
	std::vector<int> pieces;
	std::vector<char> freeEnds( n * 2, 0 ), roundEnds( n * 2, 0 );
	float maxRadius = 0;
	for ( size_t a = 0; a < n; a++ ) roads[a].bFreeEnd[0] = roads[a].bFreeEnd[1] = roads[a].bRoundEnd[0] = roads[a].bRoundEnd[1] = false;
	for ( size_t a = 0; a < n; a++ )
	{
		const sSplinePaveRoad& ra = roads[a];
		maxRadius = std::max( maxRadius, ra.radius );
		if ( ra.bClosed || ra.x.size() < 2 ) continue;
		for ( int e = 0; e < 2; e++ )
		{
			const float ex = e ? ra.x.back() : ra.x.front(), ez = e ? ra.z.back() : ra.z.front();
			const float rect[4] = { ex, ez, ex, ez };
			bool bJoined = false, bThrough = false;
			int endsMet = 0;
			for ( size_t b = 0; b < n; b++ )
			{
				const sSplinePaveRoad& rb = roads[b];
				const float reach = rb.halfWidth + SPLINE_UNITS_PER_M * 2.0f;
				if ( b == a || rb.x.size() < 2 ) continue;
				if ( rb.bounds[0] - reach > ex || rb.bounds[2] + reach < ex || rb.bounds[1] - reach > ez || rb.bounds[3] + reach < ez ) continue;
				spline_pavesegments( rb, rect, reach, pieces );
				if ( pieces.empty() ) continue;
				sSplinePaveNear p;
				spline_pavenear( rb, pieces, ex, ez, p );
				if ( p.d > SPLINE_UNITS_PER_M ) continue;
				bJoined = true;
				// the other road's end at this one, their widths alike, the way turning between them by over 11 degrees
				int other = -1;
				for ( int f = 0; f < 2 && !rb.bClosed; f++ )
				{
					const float fx = f ? rb.x.back() : rb.x.front(), fz = f ? rb.z.back() : rb.z.front();
					if ( (fx - ex) * (fx - ex) + (fz - ez) * (fz - ez) <= SPLINE_UNITS_PER_M * SPLINE_UNITS_PER_M ) other = f;
				}
				if ( other < 0 ) { bThrough = true; continue; }
				endsMet++;
				const size_t la = ra.x.size() - 1, lb = rb.x.size() - 1;
				const float ax = e ? ra.x[la] - ra.x[la-1] : ra.x[0] - ra.x[1], az = e ? ra.z[la] - ra.z[la-1] : ra.z[0] - ra.z[1];
				const float bx = other ? rb.x[lb-1] - rb.x[lb] : rb.x[1] - rb.x[0], bz = other ? rb.z[lb-1] - rb.z[lb] : rb.z[1] - rb.z[0];
				const float lens = sqrtf( (ax * ax + az * az) * (bx * bx + bz * bz) );
				if ( lens <= 0 || (ax * bx + az * bz) / lens > 0.98f || std::min( ra.halfWidth, rb.halfWidth ) < std::max( ra.halfWidth, rb.halfWidth ) * 0.7f ) bThrough = true;
			}
			freeEnds[ a * 2 + e ] = bJoined ? 0 : 1;
			roundEnds[ a * 2 + e ] = g_iSplineRoundEnds && endsMet == 1 && !bThrough ? 1 : 0;
		}
	}
	for ( size_t a = 0; a < n; a++ ) for ( int e = 0; e < 2; e++ ) { roads[a].bFreeEnd[e] = freeEnds[ a * 2 + e ] != 0; roads[a].bRoundEnd[e] = roundEnds[ a * 2 + e ] != 0; }

	// the turns: each road's kerbs walked by each road it meets, the other road's pieces in cells
	std::vector<sSplinePaveTurn> turns;
	std::unordered_map<int64_t, std::vector<int>> cells;
	auto cellKey = []( int x, int z ) { return ((int64_t)x << 32) | (uint32_t)z; };
	for ( size_t b = 0; b < n; b++ )
	{
		const sSplinePaveRoad& rb = roads[b];
		if ( rb.x.size() < 2 ) continue;
		const float cell = rb.halfWidth + maxRadius + SPLINE_UNITS_PER_M * 2.0f;
		cells.clear();
		for ( int k = 0; k + 1 < (int)rb.x.size(); k++ ) cells[ cellKey( (int)floorf( (rb.x[k] + rb.x[k+1]) * 0.5f / cell ), (int)floorf( (rb.z[k] + rb.z[k+1]) * 0.5f / cell ) ) ].push_back( k );
		for ( size_t a = 0; a < n; a++ )
		{
			const sSplinePaveRoad& ra = roads[a];
			if ( a == b || !meets[ a * n + b ] || ra.x.size() < 2 ) continue;
			const float r = std::max( ra.radius, rb.radius );
			if ( r <= 0 ) continue;
			for ( int side = 0; side < 2; side++ )
			{
				const float sign = side ? 1.0f : -1.0f, walk = SPLINE_PAVE_WALK( side );
				float prevD = 0, prevX = 0, prevZ = 0;
				int prevSide = 0;
				for ( int i = 0; i < (int)ra.x.size(); i++ )
				{
					// the other road's carriageway's distance from this kerb point (far, past a cell)
					const float kx = ra.x[i] + ra.nx[i] * sign * ra.halfWidth, kz = ra.z[i] + ra.nz[i] * sign * ra.halfWidth;
					float d = r + cell;
					int otherSide = 0;
					if ( kx > rb.bounds[0] - cell && kx < rb.bounds[2] + cell && kz > rb.bounds[1] - cell && kz < rb.bounds[3] + cell )
					{
						pieces.clear();
						const int cx = (int)floorf( kx / cell ), cz = (int)floorf( kz / cell );
						for ( int dz = -1; dz <= 1; dz++ )
						{
							for ( int dx = -1; dx <= 1; dx++ )
							{
								auto it = cells.find( cellKey( cx + dx, cz + dz ) );
								if ( it != cells.end() ) pieces.insert( pieces.end(), it->second.begin(), it->second.end() );
							}
						}
						if ( !pieces.empty() )
						{
							sSplinePaveNear p;
							spline_pavenear( rb, pieces, kx, kz, p );
							d = std::min( p.d, r + cell );
							otherSide = p.lateral >= 0 ? 1 : 0;
						}
					}
					if ( i > 0 && (prevD < r) != (d < r) )
					{
						const float t = (prevD - r) / (prevD - d);
						sSplinePaveTurn turn;
						turn.road = (int)a;
						turn.side = side;
						turn.other = (int)b;
						turn.otherSide = d < r ? otherSide : prevSide;
						// in the walk's order, into the corner where it comes within the radius
						turn.bInto = walk > 0 ? d < r : prevD < r;
						turn.x = prevX + (kx - prevX) * t;
						turn.z = prevZ + (kz - prevZ) * t;
						turn.u = walk * (ra.kerbS[side][ i - 1 ] + (ra.kerbS[side][i] - ra.kerbS[side][ i - 1 ]) * t);
						const float len = sqrtf( (kx - prevX) * (kx - prevX) + (kz - prevZ) * (kz - prevZ) );
						if ( len > 0 ) { turn.tx = walk * (kx - prevX) / len; turn.tz = walk * (kz - prevZ) / len; }
						turns.push_back( turn );
					}
					prevD = d;
					prevX = kx;
					prevZ = kz;
					prevSide = otherSide;
				}
			}
		}
	}

	// each turn into a corner paired with the nearest turn out of it on the other's kerb, nearest pairs first
	std::unordered_map<int64_t, std::vector<int>> outOf;
	for ( int j = 0; j < (int)turns.size(); j++ ) if ( !turns[j].bInto ) outOf[ ((int64_t)turns[j].road << 32) | (uint32_t)turns[j].other ].push_back( j );
	struct sPair { float dist; int into, out; };
	std::vector<sPair> pairs;
	for ( int i = 0; i < (int)turns.size(); i++ )
	{
		const sSplinePaveTurn& in = turns[i];
		if ( !in.bInto ) continue;
		auto it = outOf.find( ((int64_t)in.other << 32) | (uint32_t)in.road );
		if ( it == outOf.end() ) continue;
		const float r = std::max( roads[ in.road ].radius, roads[ in.other ].radius );
		for ( int j : it->second )
		{
			const sSplinePaveTurn& out = turns[j];
			if ( out.side != in.otherSide || out.otherSide != in.side ) continue;
			const float dist = sqrtf( (out.x - in.x) * (out.x - in.x) + (out.z - in.z) * (out.z - in.z) );
			if ( dist <= r * 4.0f + SPLINE_UNITS_PER_M * 2.0f ) pairs.push_back( { dist, i, j } );
		}
	}
	std::sort( pairs.begin(), pairs.end(), []( const sPair& p, const sPair& q ) { return p.dist < q.dist; } );
	std::vector<char> used( turns.size(), 0 );
	for ( const sPair& pair : pairs )
	{
		if ( used[ pair.into ] || used[ pair.out ] ) continue;
		used[ pair.into ] = used[ pair.out ] = 1;
		const sSplinePaveTurn& in = turns[ pair.into ];
		const sSplinePaveTurn& out = turns[ pair.out ];
		const sSplinePaveRoad& rf = roads[ in.road ];
		const sSplinePaveRoad& rt = roads[ out.road ];
		sSplinePaveCorner corner;
		corner.from = in.road;
		corner.fromSide = in.side;
		corner.to = out.road;
		corner.toSide = out.side;
		corner.x = (in.x + out.x) * 0.5f;
		corner.z = (in.z + out.z) * 0.5f;
		corner.r = std::max( rf.radius, rt.radius );
		corner.uFrom = in.u;
		corner.uTo = out.u;
		// the curve's length: an arc through the two ends turning as the kerbs do; where the kerb turns back on itself
		// (past 126 to 140 degrees, two roads side by side) the rounded kerb's own length, drawn out along the roads (the
		// arc was half a fork's nose, its tiles stretched round it)
		const float turn = acosf( std::min( 1.0f, std::max( -1.0f, in.tx * out.tx + in.tz * out.tz ) ) );
		float arc = turn > 1e-3f ? pair.dist * (turn * 0.5f) / sinf( turn * 0.5f ) : pair.dist;
		const float back = std::min( 1.0f, std::max( 0.0f, (turn - 2.2f) / 0.25f ) );
		corner.alongside = back * back * (3.0f - 2.0f * back);
		if ( corner.alongside > 0 ) arc += (spline_pavecurvelength( corner.r, cosf( turn ) ) - arc) * corner.alongside;
		corner.bRound = turn >= 0.2f;
		// the outside of a corner of two ends (the kerbs' walk turning towards the road): their round ends are the kerb, its
		// length each kerb's to its end and the arc between
		for ( int e = 0; e < 2 && in.tx * out.tz - in.tz * out.tx > 0; e++ )
		{
			if ( !rf.bRoundEnd[e] ) continue;
			const float ex = e ? rf.x.back() : rf.x.front(), ez = e ? rf.z.back() : rf.z.front();
			for ( int f = 0; f < 2; f++ )
			{
				if ( !rt.bRoundEnd[f] ) continue;
				const float fx = f ? rt.x.back() : rt.x.front(), fz = f ? rt.z.back() : rt.z.front();
				if ( (fx - ex) * (fx - ex) + (fz - ez) * (fz - ez) > SPLINE_UNITS_PER_M * SPLINE_UNITS_PER_M ) continue;
				if ( (corner.x - ex) * (corner.x - ex) + (corner.z - ez) * (corner.z - ez) > (rf.halfWidth * 2.0f + corner.r) * (rf.halfWidth * 2.0f + corner.r) ) continue;
				const float uEnd = SPLINE_PAVE_WALK( in.side ) * (e ? rf.kerbS[ in.side ].back() : rf.kerbS[ in.side ].front());
				const float uStart = SPLINE_PAVE_WALK( out.side ) * (f ? rt.kerbS[ out.side ].back() : rt.kerbS[ out.side ].front());
				arc = std::max( 0.0f, uEnd - in.u ) + std::max( 0.0f, out.u - uStart ) + turn * (rf.halfWidth + rt.halfWidth) * 0.5f;
				corner.bRound = false;
				corner.alongside = 0;
			}
		}
		corner.offset = corner.uFrom + arc - corner.uTo;
		const bool bFromPaved = rf.material >= 0 && (rf.sides & (in.side ? SPLINE_PAVE_RIGHT : SPLINE_PAVE_LEFT));
		const bool bToPaved = rt.material >= 0 && (rt.sides & (out.side ? SPLINE_PAVE_RIGHT : SPLINE_PAVE_LEFT));
		if ( bFromPaved && bToPaved && rf.material == rt.material && fabsf( rf.tile - rt.tile ) < 0.01f )
		{
			// alike: a whole number of tiles, the curve not squeezed below half its length
			float tiles = roundf( corner.offset / rf.tile );
			if ( tiles * rf.tile - corner.uFrom + corner.uTo < arc * 0.5f ) tiles += 1.0f;
			corner.offset = tiles * rf.tile;
		}
		corners.push_back( corner );
	}
}

// the roads near a rectangle, in the list's order (their places in it, and each one's place among them), their pieces
// near it, and the corners near it between them; false where none of the roads has pavements
static bool spline_paveroadsnear( const std::vector<sSplinePaveRoad>& roads, const std::vector<sSplinePaveCorner>& corners, const float* rect, float reach, std::vector<int>& nearRoads, std::vector<int>& nearIndex, std::vector<std::vector<int>>& segs, std::vector<const sSplinePaveCorner*>& nearCorners, float* pMaxWidth )
{
	nearRoads.clear();
	segs.clear();
	nearCorners.clear();
	bool bAnyPave = false;
	float maxWidth = 0;
	for ( int ri = 0; ri < (int)roads.size(); ri++ )
	{
		const sSplinePaveRoad& pr = roads[ ri ];
		if ( pr.bounds[0] - reach > rect[2] || pr.bounds[2] + reach < rect[0] || pr.bounds[1] - reach > rect[3] || pr.bounds[3] + reach < rect[1] ) continue;
		std::vector<int> pieces;
		spline_pavesegments( pr, rect, pr.halfWidth + reach, pieces );
		if ( pieces.empty() ) continue;
		nearRoads.push_back( ri );
		segs.push_back( pieces );
		if ( pr.sides ) { bAnyPave = true; maxWidth = std::max( maxWidth, pr.width ); }
	}
	if ( pMaxWidth ) *pMaxWidth = maxWidth;
	if ( !bAnyPave ) return false;
	nearIndex.assign( roads.size(), -1 );
	for ( int c = 0; c < (int)nearRoads.size(); c++ ) nearIndex[ nearRoads[c] ] = c;
	for ( const sSplinePaveCorner& corner : corners )
	{
		if ( nearIndex[ corner.from ] < 0 || nearIndex[ corner.to ] < 0 ) continue;
		const float gate = corner.r * 4.0f + reach * 2.0f;
		if ( corner.x + gate < rect[0] || corner.x - gate > rect[2] || corner.z + gate < rect[1] || corner.z - gate > rect[3] ) continue;
		nearCorners.push_back( &corner );
	}
	return true;
}

// the kerb's outline at a point: each near road's distance and side (nears, in the near roads' order), the nearest of them
// (its place among them, -1 none) and the outline's distance, negative inside: the roads joined in the list's order, a
// corner rounded on the larger radius of the nearest road so far and this one where their kerbs meet in one
static float spline_paveoutlineat( const std::vector<sSplinePaveRoad>& roads, const std::vector<int>& nearRoads, const std::vector<std::vector<int>>& segs, const std::vector<char>& meets, const sSplinePaveCorner* const* pCorners, size_t cornerCount, float reach, float px, float pz, std::vector<sSplinePaveNear>& nears, int* pArg )
{
	const int C = (int)nearRoads.size();
	nears.resize( C );
	float D = FLT_MAX, dMin = FLT_MAX;
	int arg = -1;
	for ( int c = 0; c < C; c++ )
	{
		sSplinePaveNear& p = nears[c];
		spline_pavenear( roads[ nearRoads[c] ], segs[c], px, pz, p );
		const sSplinePaveCorner* pRound = nullptr;
		if ( arg >= 0 && meets[ (size_t)nearRoads[ arg ] * roads.size() + nearRoads[c] ] )
		{
			const int argSide = nears[ arg ].lateral >= 0 ? 1 : 0;
			pRound = spline_pavecornerat( pCorners, cornerCount, nearRoads[ arg ], argSide, nearRoads[c], p.lateral >= 0 ? 1 : 0, px, pz, reach );
		}
		if ( arg < 0 ) D = p.d;
		else if ( !pRound || !pRound->bRound ) D = std::min( D, p.d );
		else D = spline_paveround( D, p.d, std::max( roads[ nearRoads[ arg ] ].radius, roads[ nearRoads[c] ].radius ), nears[ arg ].gx, nears[ arg ].gz, p.gx, p.gz );
		if ( p.d < dMin ) { dMin = p.d; arg = c; }
	}
	*pArg = arg;
	return D;
}

//
// Fills. A Fill Block's point paves the block round it out to the roads' kerbs, and a Paved Area (a closed road with Fill
// Inside) its inside. Each is a grid over its area, SPLINE_FILL_STEP apart: which cells are inside, the kerb outline's
// distance there, the nearest road's pavement width and the pavements' surface and kerb (blended from the roads nearest,
// as the pavements' build blends them), and the top of the paving: the pavements' own out to their width, and beyond it a
// smooth surface over the rest (Laplace's, from the pavements round it), so it meets each at its height with no crease
// where the nearest kerb changes. The pavements' build carries each road's pavement on past its width over a fill, tiled
// square to the world, as far as the next road's; the bake flattens the ground under it, paints it and clears it
//

#define SPLINE_FILL_STEP 40.0f // the fill's grid (about a metre)
#define SPLINE_FILL_MAXCELLS 250000 // a Fill Block spreading past this (about 500 m square) is not closed in by roads
#define SPLINE_FILL_BLEND 60.0f // past a pavement's width its surface turns into the fill's over this (1.5 m)

struct sSplineFill
{
	int si = -1; // its spline: a Fill Block's point, or a Paved Area's road
	bool bOpen = false; // a Fill Block's point not closed in by roads, or on a carriageway: no fill
	float x0 = 0, z0 = 0; // its first cell
	int nx = 0, nz = 0;
	std::vector<uint8_t> in;
	std::vector<float> D, W, H, K, Y, dist; // per cell: the outline's distance (FLT_MAX no road near), width, surface, kerb, the top, and how far in from the pavements
	std::vector<int> mat; // the nearest road's paint
	std::vector<float> GX, GZ; // per cell: the way from the nearest road's centre line to it
	float maxW = 0, maxDist = 0;
	int cells = 0; // inside
	float bounds[4] = { 0, 0, -1, -1 };
	// its grid square to its longest side (spline_filllay): the tiles' way along (ax, az; across it turned a right angle
	// toward z), and where they start (on that side's kerb, so its first row is whole, at its first corner)
	float longAx = 1, longAz = 0, longOx = 0, longOz = 0;
	// as built (spline_updatepavements): the grid its pavements and fill are tiled on, by its spline's settings, and its
	// own paving (a material in the build's list, -1 none: the roads'), what it covers and its tile's size
	float ax = 1, az = 0, ox = 0, oz = 0;
	int material = -1, mode = SPLINE_FILLMODE_ROADS;
	float tile = 39.37f;
};
static std::vector<sSplineFill> g_SplineFills;
static uint64_t g_SplineFillsFor = 0;

// the fill at a point: none if no fill's cell inside is there
static const sSplineFill* spline_fillat( float x, float z )
{
	for ( const sSplineFill& f : g_SplineFills )
	{
		if ( f.cells == 0 || x < f.bounds[0] || x > f.bounds[2] || z < f.bounds[1] || z > f.bounds[3] ) continue;
		const int ix = (int)floorf( (x - f.x0) / SPLINE_FILL_STEP + 0.5f ), iz = (int)floorf( (z - f.z0) / SPLINE_FILL_STEP + 0.5f );
		if ( ix < 0 || iz < 0 || ix >= f.nx || iz >= f.nz ) continue;
		if ( f.in[ (size_t)iz * f.nx + ix ] ) return &f;
	}
	return nullptr;
}

// the fill whose block a pavement's triangle lies in (none: not a fill's), from its middle and the way into the block there
// (the kerb outline's distance growing): a step past the pavement's back (the fill's cells leave a strip along the kerb),
// else where it is
static const sSplineFill* spline_fillblockat( float x, float z, float gx, float gz, float back )
{
	const float len = sqrtf( gx * gx + gz * gz );
	if ( len > 0.1f )
	{
		const float step = std::max( 0.0f, back ) + SPLINE_FILL_STEP * 1.5f;
		const sSplineFill* pF = spline_fillat( x + gx / len * step, z + gz / len * step );
		if ( pF ) return pF;
	}
	return spline_fillat( x, z );
}

// a point's tiles on a fill's grid as built
static inline void spline_filltiles( const sSplineFill& f, float x, float z, float tile, float* pU, float* pV )
{
	const float dx = x - f.ox, dz = z - f.oz;
	*pU = (dx * f.ax + dz * f.az) / tile;
	*pV = (dz * f.ax - dx * f.az) / tile;
}

// the top of a fill's paving at a point, between its cells
static float spline_fillheight( const sSplineFill& f, float x, float z )
{
	const float gx = std::min( (float)f.nx - 1.001f, std::max( 0.0f, (x - f.x0) / SPLINE_FILL_STEP ) );
	const float gz = std::min( (float)f.nz - 1.001f, std::max( 0.0f, (z - f.z0) / SPLINE_FILL_STEP ) );
	const int ix = (int)gx, iz = (int)gz;
	const float fx = gx - ix, fz = gz - iz;
	const size_t a = (size_t)iz * f.nx + ix;
	return (f.Y[ a ] * (1.0f - fx) + f.Y[ a + 1 ] * fx) * (1.0f - fz) + (f.Y[ a + f.nx ] * (1.0f - fx) + f.Y[ a + f.nx + 1 ] * fx) * fz;
}

// how far the roads a rectangle's pavements are built from must reach for the fills in it (0 none there): from its cells
// inside a fill out to the pavements round them
static float spline_fillreach( const float* rect )
{
	float reach = 0;
	for ( const sSplineFill& f : g_SplineFills )
	{
		if ( f.cells == 0 || !spline_overlap( f.bounds, rect ) ) continue;
		const int ix0 = std::max( 0, (int)floorf( (rect[0] - f.x0) / SPLINE_FILL_STEP ) ), iz0 = std::max( 0, (int)floorf( (rect[1] - f.z0) / SPLINE_FILL_STEP ) );
		const int ix1 = std::min( f.nx - 1, (int)ceilf( (rect[2] - f.x0) / SPLINE_FILL_STEP ) ), iz1 = std::min( f.nz - 1, (int)ceilf( (rect[3] - f.z0) / SPLINE_FILL_STEP ) );
		for ( int iz = iz0; iz <= iz1; iz++ )
		{
			for ( int ix = ix0; ix <= ix1; ix++ )
			{
				const size_t c = (size_t)iz * f.nx + ix;
				if ( f.in[ c ] ) reach = std::max( reach, f.dist[ c ] + f.maxW + SPLINE_FILL_STEP * 4.0f );
			}
		}
	}
	return reach;
}

// a chunk's pavements as one mesh (0 none): the roads near it, which of them meet, their corners, their materials
static uint64_t spline_buildpavechunk( int cx, int cz, const std::vector<sSplinePaveRoad>& roads, const std::vector<char>& meets, const std::vector<sSplinePaveCorner>& corners, const std::vector<uint64_t>& materials, float reachIn, std::vector<float>& triangles )
{
	const float size = SPLINE_PAVE_STEP * SPLINE_PAVE_CELLS;
	const float rect[4] = { cx * size, cz * size, (cx + 1) * size, (cz + 1) * size };
	// over a fill, the roads round it however far its middle is from them
	const float reach = std::max( reachIn, spline_fillreach( rect ) );

	// the roads near it, in the list's order, their pieces near it, and the corners near it
	std::vector<int> nearRoads, nearIndex;
	std::vector<std::vector<int>> segs;
	std::vector<const sSplinePaveCorner*> nearCorners;
	float maxWidth = 0;
	if ( !spline_paveroadsnear( roads, corners, rect, reach, nearRoads, nearIndex, segs, nearCorners, &maxWidth ) ) return 0;
	const int C = (int)nearRoads.size();
	const int N = SPLINE_PAVE_CELLS + 1;

	// the grid's points: each road's distance, across, along (the nearest piece's and swept), kerb lengths swept and
	// surface; the outline's distance (rounded corners), the surface and the kerb height blended from the roads nearest;
	// each paved road's tiles' length along each kerb's walk (turned round a corner)
	std::vector<char> done( (size_t)N * N, 0 );
	std::vector<float> fd( (size_t)C * N * N ), flat( (size_t)C * N * N ), falong( (size_t)C * N * N ), fsweep( (size_t)C * N * N );
	std::vector<float> fk0( (size_t)C * N * N ), fk1( (size_t)C * N * N ), fu0( (size_t)C * N * N ), fu1( (size_t)C * N * N );
	std::vector<uint8_t> fsides( (size_t)C * N * N ); // the sides paved where each road's swept line is
	std::vector<float> fnx( (size_t)C * N * N ), fnz( (size_t)C * N * N ); // each road's normal at its nearest piece
	std::vector<float> fnose( (size_t)C * N * N, 0.0f ); // within a fork's nose: its corner's alongside, and the other road
	std::vector<int> fnoseWith( (size_t)C * N * N, -1 );
	std::vector<float> fD( (size_t)N * N, FLT_MAX ), fH( (size_t)N * N, 0 ), fK( (size_t)N * N, 0 );
	std::vector<float> hRoad( C );
	std::vector<sSplinePaveNear> nears;
	auto computePoint = [&]( int ix, int iz )
	{
		const size_t v = (size_t)iz * N + ix;
		if ( done[ v ] ) return;
		done[ v ] = 1;
		const float px = rect[0] + ix * SPLINE_PAVE_STEP, pz = rect[1] + iz * SPLINE_PAVE_STEP;
		int arg = -1;
		const float D = spline_paveoutlineat( roads, nearRoads, segs, meets, nearCorners.data(), nearCorners.size(), reach, px, pz, nears, &arg );
		const float dMin = arg >= 0 ? nears[ arg ].d : FLT_MAX;
		for ( int c = 0; c < C; c++ )
		{
			const sSplinePaveRoad& pr = roads[ nearRoads[c] ];
			const sSplinePaveNear& p = nears[c];
			const size_t at = (size_t)c * N * N + v;
			fd[ at ] = p.d; flat[ at ] = p.lateral;
			fnx[ at ] = p.k >= 0 ? pr.nx[ p.k ] : 0.0f; fnz[ at ] = p.k >= 0 ? pr.nz[ p.k ] : 0.0f;
			falong[ at ] = p.along;
			fsweep[ at ] = 0; fk0[ at ] = 0; fk1[ at ] = 0; fsides[ at ] = 0;
			if ( p.k >= 0 )
			{
				int k = p.k;
				float t = 0;
				spline_pavesweep( pr, p.k, px, pz, &k, &t );
				fsweep[ at ] = pr.s[k] + (pr.s[ k + 1 ] - pr.s[k]) * t;
				fk0[ at ] = pr.kerbS[0][k] + (pr.kerbS[0][ k + 1 ] - pr.kerbS[0][k]) * t;
				fk1[ at ] = pr.kerbS[1][k] + (pr.kerbS[1][ k + 1 ] - pr.kerbS[1][k]) * t;
				fsides[ at ] = pr.sampleSides[k];
			}
			hRoad[c] = p.h;
		}
		fD[ v ] = D;
		float wSum = 0, hSum = 0, kSum = 0, kW = 0;
		for ( int c = 0; c < C; c++ )
		{
			const float d = fd[ (size_t)c * N * N + v ];
			if ( d - dMin > SPLINE_PAVE_BLEND * 8.0f ) continue;
			const float w = expf( -(d - dMin) / SPLINE_PAVE_BLEND );
			wSum += w;
			hSum += w * hRoad[c];
			if ( roads[ nearRoads[c] ].sides ) { kW += w; kSum += w * roads[ nearRoads[c] ].kerb; }
		}
		fH[ v ] = wSum > 0 ? hSum / wSum : 0;
		fK[ v ] = kW > 0 ? kSum / kW : 0;

		// each paved road's length along each kerb's walk; within a corner's radius of another road it meets, turned from
		// the corner's first road's to the other's by the angle round it (as the outline's distance is rounded), wholly
		// the other's past its own road's radius (where a pavement runs round to a road without one)
		for ( int c = 0; c < C; c++ )
		{
			const sSplinePaveRoad& pr = roads[ nearRoads[c] ];
			if ( !pr.sides ) continue;
			const size_t at = (size_t)c * N * N + v;
			for ( int side = 0; side < 2; side++ )
			{
				float u = SPLINE_PAVE_WALK( side ) * (side ? fk1[ at ] : fk0[ at ]);
				int other = -1;
				float otherD = FLT_MAX;
				if ( (flat[ at ] >= 0 ? 1 : 0) == side )
				{
					for ( int k = 0; k < C; k++ )
					{
						const float r = std::max( pr.radius, roads[ nearRoads[k] ].radius );
						const float dk = fd[ (size_t)k * N * N + v ];
						if ( k == c || r <= 0 || dk >= r || dk >= otherD ) continue;
						if ( !meets[ (size_t)nearRoads[c] * roads.size() + nearRoads[k] ] ) continue;
						other = k;
						otherD = dk;
					}
				}
				const sSplinePaveCorner* pCorner = nullptr;
				if ( other >= 0 )
				{
					const int otherSide = flat[ (size_t)other * N * N + v ] >= 0 ? 1 : 0;
					pCorner = spline_pavecornerat( nearCorners.data(), nearCorners.size(), nearRoads[c], side, nearRoads[ other ], otherSide, px, pz, reach );
				}
				if ( pCorner )
				{
					const int cf = nearIndex[ pCorner->from ], ct = nearIndex[ pCorner->to ];
					const size_t af = (size_t)cf * N * N + v, ato = (size_t)ct * N * N + v;
					float uFrom = SPLINE_PAVE_WALK( pCorner->fromSide ) * (pCorner->fromSide ? fk1[ af ] : fk0[ af ]);
					float uTo = SPLINE_PAVE_WALK( pCorner->toSide ) * (pCorner->toSide ? fk1[ ato ] : fk0[ ato ]);
					uFrom = spline_pavewrap( uFrom, pCorner->uFrom, roads[ pCorner->from ].period[ pCorner->fromSide ] );
					uTo = spline_pavewrap( uTo, pCorner->uTo, roads[ pCorner->to ].period[ pCorner->toSide ] );
					const float wFrom = pCorner->r - fd[ af ], wTo = pCorner->r - fd[ ato ];
					const float f = 1.0f - atan2f( wFrom, wTo ) / 1.5707963f;
					// two roads side by side: back from the nose, where the two lengths differ by much (the walks run opposite
					// ways), each road keeps its own and the two meet in a seam between them; turned there, the tiles fanned
					// out across the whole island
					const bool bTo = pCorner->to == nearRoads[c];
					const float differ = fabsf( uTo + pCorner->offset - uFrom );
					const float keep = pCorner->alongside * std::min( 1.0f, std::max( 0.0f, (differ - pCorner->r - pr.tile) / pCorner->r ) );
					const float g = bTo ? f + keep * (1.0f - f) : f * (1.0f - keep);
					u = (1.0f - g) * uFrom + g * (uTo + pCorner->offset);
					if ( bTo ) u -= pCorner->offset;
					if ( pCorner->alongside > fnose[ at ] )
					{
						fnose[ at ] = pCorner->alongside;
						fnoseWith[ at ] = bTo ? pCorner->from : pCorner->to;
					}
				}
				(side ? fu1 : fu0)[ at ] = u;
			}
		}
	};

	// only the blocks a pavement can reach
	for ( int bz = 0; bz < SPLINE_PAVE_CELLS; bz += SPLINE_PAVE_BLOCK )
	{
		for ( int bx = 0; bx < SPLINE_PAVE_CELLS; bx += SPLINE_PAVE_BLOCK )
		{
			const float half = SPLINE_PAVE_BLOCK * SPLINE_PAVE_STEP * 0.5f;
			const float mx = rect[0] + bx * SPLINE_PAVE_STEP + half, mz = rect[1] + bz * SPLINE_PAVE_STEP + half;
			bool bNear = false;
			for ( int c = 0; c < C && !bNear; c++ )
			{
				const sSplinePaveRoad& pr = roads[ nearRoads[c] ];
				if ( !pr.sides ) continue;
				sSplinePaveNear p;
				spline_pavenear( pr, segs[c], mx, mz, p );
				if ( p.d - half * 1.4143f <= pr.width + pr.radius + SPLINE_PAVE_STEP * 2.0f ) bNear = true;
			}
			if ( !bNear && !g_SplineFills.empty() )
			{
				const float block[4] = { mx - half, mz - half, mx + half, mz + half };
				if ( spline_fillreach( block ) > 0 ) bNear = true;
			}
			if ( !bNear ) continue;
			for ( int iz = bz; iz <= bz + SPLINE_PAVE_BLOCK; iz++ ) for ( int ix = bx; ix <= bx + SPLINE_PAVE_BLOCK; ix++ ) computePoint( ix, iz );
		}
	}

	// each grid triangle cut into each road's pavement on each side
	std::vector<std::vector<float>> pos( materials.size() ), nor( materials.size() ), uv( materials.size() );
	std::vector<sSplinePaveCut> poly, scratch;
	std::vector<std::vector<sSplinePaveCut>> pieces;
	auto emit =[&]( int m, const float* p, const float* n, float u, float vv )
	{
		pos[m].insert( pos[m].end(), p, p + 3 );
		nor[m].insert( nor[m].end(), n, n + 3 );
		uv[m].push_back( u );
		uv[m].push_back( vv );
	};
	// a triangle the right way up (its front faces along n), its tiles moved by whole tiles to start near 0: a mesh keeps
	// its texture coordinates as half floats, coarse past a few hundred tiles (a long road's length along its kerb: in
	// half tile steps past 512, where the texture stood still in bands), and each triangle has its own corners
	auto emitTriangle = [&]( int m, const float* a, const float* b, const float* c, const float* uva, const float* uvb, const float* uvc, const float* n )
	{
		const float e1[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, e2[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
		const float cr[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
		const float facing = cr[0] * n[0] + cr[1] * n[1] + cr[2] * n[2];
		if ( fabsf( facing ) < 1e-6f ) return;
		const float bu = floorf( std::min( std::min( uva[0], uvb[0] ), uvc[0] ) ), bv = floorf( std::min( std::min( uva[1], uvb[1] ), uvc[1] ) );
		emit( m, a, n, uva[0] - bu, uva[1] - bv );
		if ( facing < 0 ) { emit( m, b, n, uvb[0] - bu, uvb[1] - bv ); emit( m, c, n, uvc[0] - bu, uvc[1] - bv ); }
		else { emit( m, c, n, uvc[0] - bu, uvc[1] - bv ); emit( m, b, n, uvb[0] - bu, uvb[1] - bv ); }
	};
	for ( int iz = 0; iz < SPLINE_PAVE_CELLS; iz++ )
	{
		for ( int ix = 0; ix < SPLINE_PAVE_CELLS; ix++ )
		{
			const size_t c00 = (size_t)iz * N + ix, c10 = c00 + 1, c01 = c00 + N, c11 = c01 + 1;
			if ( !done[ c00 ] || !done[ c10 ] || !done[ c01 ] || !done[ c11 ] ) continue;
			for ( int half = 0; half < 2; half++ )
			{
				const size_t tv[3] = { c00, half ? c11 : c10, half ? c01 : c11 };
				const float Dv[3] = { fD[ tv[0] ], fD[ tv[1] ], fD[ tv[2] ] };
				if ( std::max( std::max( Dv[0], Dv[1] ), Dv[2] ) < 0 ) continue;
				// over a fill each pavement carries on past its width (a second piece, pass 1)
				const sSplineFill* pFill = nullptr;
				if ( !g_SplineFills.empty() )
				{
					const float mx = rect[0] + ((float)(tv[0] % N) + (float)(tv[1] % N) + (float)(tv[2] % N)) / 3.0f * SPLINE_PAVE_STEP;
					const float mz = rect[1] + ((float)(tv[0] / N) + (float)(tv[1] / N) + (float)(tv[2] / N)) / 3.0f * SPLINE_PAVE_STEP;
					pFill = spline_fillat( mx, mz );
					if ( pFill && std::max( std::max( Dv[0], Dv[1] ), Dv[2] ) > 1e30f ) pFill = nullptr;
				}
				if ( !pFill && std::min( std::min( Dv[0], Dv[1] ), Dv[2] ) > maxWidth ) continue;
				float tx[3], tz[3];
				for ( int j = 0; j < 3; j++ )
				{
					tx[j] = rect[0] + (float)(tv[j] % N) * SPLINE_PAVE_STEP;
					tz[j] = rect[1] + (float)(tv[j] / N) * SPLINE_PAVE_STEP;
				}
				// the fill whose block its pavements are in: its own, or into the block from it by the way the outline's
				// distance grows over the triangle (a plane through its corners)
				const sSplineFill* pBlock = pFill;
				if ( !pBlock && !g_SplineFills.empty() && std::max( std::max( Dv[0], Dv[1] ), Dv[2] ) < 1e30f )
				{
					const float e1x = tx[1] - tx[0], e1z = tz[1] - tz[0], e2x = tx[2] - tx[0], e2z = tz[2] - tz[0];
					const float det = e1x * e2z - e2x * e1z;
					if ( fabsf( det ) > 1e-3f )
					{
						const float d1 = Dv[1] - Dv[0], d2 = Dv[2] - Dv[0];
						const float gx = (d1 * e2z - d2 * e1z) / det, gz = (e1x * d2 - e2x * d1) / det;
						const float mid = (Dv[0] + Dv[1] + Dv[2]) / 3.0f;
						pBlock = spline_fillblockat( (tx[0] + tx[1] + tx[2]) / 3.0f, (tz[0] + tz[1] + tz[2]) / 3.0f, gx, gz, maxWidth - mid );
					}
				}
				for ( int ci = 0; ci < C; ci++ )
				{
					const sSplinePaveRoad& own = roads[ nearRoads[ci] ];
					if ( !own.sides || own.material < 0 ) continue;
					const size_t oi = (size_t)ci * N * N;
					const float di[3] = { fd[ oi + tv[0] ], fd[ oi + tv[1] ], fd[ oi + tv[2] ] };
					if ( !pFill && std::min( std::min( di[0], di[1] ), di[2] ) > own.width + own.radius + SPLINE_PAVE_STEP * 2.0f ) continue;
					for ( int side = 0; side < 2; side++ )
					{
						if ( !(own.sides & (side ? SPLINE_PAVE_RIGHT : SPLINE_PAVE_LEFT)) ) continue;
						for ( int pass = 0; pass < (pFill ? 2 : 1); pass++ )
						{
							poly.clear();
							for ( int j = 0; j < 3; j++ )
							{
								sSplinePaveCut corner;
								corner.b[0] = j == 0 ? 1.0f : 0.0f; corner.b[1] = j == 1 ? 1.0f : 0.0f; corner.b[2] = j == 2 ? 1.0f : 0.0f;
								corner.edge = 0;
								poly.push_back( corner );
							}
							// off the carriageways (the kerb), within its width (the back), on its own side
							spline_paveclip( poly, Dv, SPLINE_PAVE_KERB, scratch );
							const float back[3] = { own.width - Dv[0], own.width - Dv[1], own.width - Dv[2] };
							if ( pass == 1 )
							{
								// the fill's piece: past the pavement's width, carried on from it with no face
								const float beyond[3] = { -back[0], -back[1], -back[2] };
								if ( poly.size() >= 3 ) spline_paveclip( poly, beyond, SPLINE_PAVE_SEAM, scratch );
							}
							else if ( poly.size() >= 3 ) spline_paveclip( poly, back, pFill ? SPLINE_PAVE_SEAM : SPLINE_PAVE_BACK, scratch );
							const float sign = side ? 1.0f : -1.0f;
							const float across[3] = { sign * flat[ oi + tv[0] ], sign * flat[ oi + tv[1] ], sign * flat[ oi + tv[2] ] };
							const int otherSide = side ? SPLINE_PAVE_LEFT : SPLINE_PAVE_RIGHT;
							if ( poly.size() >= 3 ) spline_paveclip( poly, across, (own.sides & otherSide) ? SPLINE_PAVE_SEAM : SPLINE_PAVE_END, scratch );
							// a square stop at a free end, level with the carriageway's
							const float ends[3] = { falong[ oi + tv[0] ], falong[ oi + tv[1] ], falong[ oi + tv[2] ] };
							if ( pass == 0 && poly.size() >= 3 && own.bFreeEnd[0] && std::min( std::min( ends[0], ends[1] ), ends[2] ) < 0 ) spline_paveclip( poly, ends, SPLINE_PAVE_END, scratch );
							const float length = own.s.empty() ? 0.0f : own.s.back();
							if ( pass == 0 && poly.size() >= 3 && own.bFreeEnd[1] && std::max( std::max( ends[0], ends[1] ), ends[2] ) > length )
							{
								const float f[3] = { length - ends[0], length - ends[1], length - ends[2] };
								spline_paveclip( poly, f, SPLINE_PAVE_END, scratch );
							}
							pieces.clear();
							// along the segments paved on this side: a square stop at a node where the next isn't (by the
							// length along the road's swept lines, linear across the triangle)
							const uint8_t bit = (uint8_t)(side ? SPLINE_PAVE_RIGHT : SPLINE_PAVE_LEFT);
							const int pavedCorners = ((fsides[ oi + tv[0] ] & bit) ? 1 : 0) + ((fsides[ oi + tv[1] ] & bit) ? 1 : 0) + ((fsides[ oi + tv[2] ] & bit) ? 1 : 0);
							if ( poly.size() >= 3 && (pavedCorners == 3 || pass == 1) ) pieces.push_back( poly );
							else if ( poly.size() >= 3 && pavedCorners > 0 )
							{
								const float sa[3] = { fsweep[ oi + tv[0] ], fsweep[ oi + tv[1] ], fsweep[ oi + tv[2] ] };
								const float sMin = std::min( std::min( sa[0], sa[1] ), sa[2] ), sMax = std::max( std::max( sa[0], sa[1] ), sa[2] );
								const int segCount = (int)own.segSides.size();
								for ( int a = 0; a < segCount; a++ )
								{
									if ( !(own.segSides[a] & bit) ) continue;
									int b = a;
									while ( b + 1 < segCount && (own.segSides[ b + 1 ] & bit) ) b++;
									// the run's length along the road, open past the line's ends
									const float lo = a == 0 ? -FLT_MAX : own.nodeS[a], hi = b == segCount - 1 ? FLT_MAX : own.nodeS[ b + 1 ];
									a = b;
									if ( hi < sMin || lo > sMax ) continue;
									std::vector<sSplinePaveCut> run = poly;
									if ( lo > -FLT_MAX )
									{
										const float f[3] = { sa[0] - lo, sa[1] - lo, sa[2] - lo };
										spline_paveclip( run, f, SPLINE_PAVE_END, scratch );
									}
									if ( hi < FLT_MAX && run.size() >= 3 )
									{
										const float f[3] = { hi - sa[0], hi - sa[1], hi - sa[2] };
										spline_paveclip( run, f, SPLINE_PAVE_END, scratch );
									}
									if ( run.size() >= 3 ) pieces.push_back( run );
								}
							}
							// between two paved roads side by side (the strip between them, the two running within 35 degrees of each
							// other, out to the rule as before by 50: a narrow wedge where two roads close fanned its tiles round the
							// corner; none past either road's open end, where a point's side is taken
							// from the line carried on straight, which the inside of a bend crosses where two roads join end to end) the
							// strip takes the wider pavement's tiles and texture (the longer road's when they are as wide) kerb to kerb:
							// each road kept its own half, their rows meeting out of line in a seam down the middle, and fanned round a
							// fork's nose. The halves stay as they are; only their tiles change
							int stripOwner = -1, ownedWith = -1;
							float wStrip[3] = { 0, 0, 0 }, wOwned[3] = { 0, 0, 0 };
							for ( int ck = 0; ck < C; ck++ )
							{
								if ( ck == ci ) continue;
								const sSplinePaveRoad& other = roads[ nearRoads[ck] ];
								if ( pass == 1 || !other.sides || other.material < 0 || own.width <= 0 || other.width <= 0 ) continue;
								const float ownLength = own.s.empty() ? 0.0f : own.s.back(), otherLength = other.s.empty() ? 0.0f : other.s.back();
								const bool bOtherOwns = other.width > own.width || (other.width == own.width && (otherLength > ownLength || (otherLength == ownLength && other.si < own.si)));
								const size_t ok = (size_t)ck * N * N;
								const float facing = flat[ ok + tv[0] ] + flat[ ok + tv[1] ] + flat[ ok + tv[2] ];
								const uint8_t facingBit = (uint8_t)(facing >= 0 ? SPLINE_PAVE_RIGHT : SPLINE_PAVE_LEFT);
								if ( !((fsides[ ok + tv[0] ] | fsides[ ok + tv[1] ] | fsides[ ok + tv[2] ]) & facingBit) ) continue;
								const bool bOwnLoop = own.period[0] > 0 || own.period[1] > 0, bOtherLoop = other.period[0] > 0 || other.period[1] > 0;
								float w[3];
								for ( int j = 0; j < 3; j++ )
								{
									const float sOwn = flat[ oi + tv[j] ] >= 0 ? 1.0f : -1.0f, sOther = flat[ ok + tv[j] ] >= 0 ? 1.0f : -1.0f;
									const float q = -sOwn * sOther * (fnx[ oi + tv[j] ] * fnx[ ok + tv[j] ] + fnz[ oi + tv[j] ] * fnz[ ok + tv[j] ]);
									w[j] = std::min( 1.0f, std::max( 0.0f, (q - 0.64279f) / (0.81915f - 0.64279f) ) );
									const float aOwn = falong[ oi + tv[j] ], aOther = falong[ ok + tv[j] ];
									if ( !bOwnLoop ) w[j] *= std::min( 1.0f, std::max( 0.0f, 1.0f + std::min( aOwn, ownLength - aOwn ) / SPLINE_PAVE_STEP ) );
									if ( !bOtherLoop ) w[j] *= std::min( 1.0f, std::max( 0.0f, 1.0f + std::min( aOther, otherLength - aOther ) / SPLINE_PAVE_STEP ) );
									// a fork's nose between the two is side by side right round its tip, where the roads part at more than
									// the angle: its tiles had turned round the curve, fanned and crowded
									const int vj = (int)tv[j];
									if ( fnoseWith[ oi + vj ] == nearRoads[ck] ) w[j] = std::max( w[j], fnose[ oi + vj ] );
									if ( fnoseWith[ ok + vj ] == nearRoads[ci] ) w[j] = std::max( w[j], fnose[ ok + vj ] );
									// only where the two pavements meet (the gap between the carriageways no wider than both), not a block away
									if ( fd[ oi + tv[j] ] + fd[ ok + tv[j] ] > own.width + other.width + SPLINE_PAVE_STEP * 2.0f ) w[j] = 0;
								}
								if ( !bOtherOwns )
								{
									// this one's strip: its own tiles out from its kerb as the other half takes them (the plain distance from
									// its carriageway, not the outline's, which a meeting rounds)
									if ( std::max( std::max( w[0], w[1] ), w[2] ) > std::max( std::max( wOwned[0], wOwned[1] ), wOwned[2] ) ) ownedWith = other.si;
									for ( int j = 0; j < 3; j++ ) wOwned[j] = std::max( wOwned[j], w[j] );
								}
								else if ( std::max( std::max( w[0], w[1] ), w[2] ) > std::max( std::max( wStrip[0], wStrip[1] ), wStrip[2] ) )
								{
									stripOwner = ck;
									for ( int j = 0; j < 3; j++ ) wStrip[j] = w[j];
								}
							}
							// nearer this road than any other with a pavement facing it, and behind a narrower one as far as its own
							// width from its kerb (the corner filled); beside a road without one that it meets, as far as the
							// corner's curve (within the radius of its own carriageway)
							for ( int ck = 0; ck < C && !pieces.empty(); ck++ )
							{
								if ( ck == ci ) continue;
								const sSplinePaveRoad& other = roads[ nearRoads[ck] ];
								const size_t ok = (size_t)ck * N * N;
								const float dk[3] = { fd[ ok + tv[0] ], fd[ ok + tv[1] ], fd[ ok + tv[2] ] };
								if ( std::min( std::min( dk[0] - di[0], dk[1] - di[1] ), dk[2] - di[2] ) >= 0 ) continue;
								const float facing = flat[ ok + tv[0] ] + flat[ ok + tv[1] ] + flat[ ok + tv[2] ];
								const uint8_t facingBit = (uint8_t)(facing >= 0 ? SPLINE_PAVE_RIGHT : SPLINE_PAVE_LEFT);
								const bool bPaved = ((fsides[ ok + tv[0] ] | fsides[ ok + tv[1] ] | fsides[ ok + tv[2] ]) & facingBit) != 0;
								const bool bMeets = meets[ (size_t)nearRoads[ci] * roads.size() + nearRoads[ck] ] != 0;
								if ( pass == 1 && !bPaved ) continue; // a fill runs on to the kerb of a road without a pavement
								float f[3];
								for ( int j = 0; j < 3; j++ ) f[j] = (!bPaved && bMeets ? std::max( dk[j], own.radius ) : dk[j]) - di[j];
								if ( !bPaved || other.width >= own.width || pass == 1 )
								{
									for ( std::vector<sSplinePaveCut>& piece : pieces ) spline_paveclip( piece, f, bPaved ? SPLINE_PAVE_SEAM : SPLINE_PAVE_END, scratch );
								}
								else
								{
									const float behind[3] = { -f[0], -f[1], -f[2] };
									const float beyond[3] = { Dv[0] - other.width, Dv[1] - other.width, Dv[2] - other.width };
									const float within[3] = { own.width - di[0], own.width - di[1], own.width - di[2] };
									const size_t had = pieces.size();
									for ( size_t pi = 0; pi < had; pi++ )
									{
										std::vector<sSplinePaveCut> corner = pieces[ pi ];
										spline_paveclip( pieces[ pi ], f, SPLINE_PAVE_SEAM, scratch );
										spline_paveclip( corner, behind, SPLINE_PAVE_SEAM, scratch );
										if ( corner.size() >= 3 ) spline_paveclip( corner, beyond, SPLINE_PAVE_SEAM, scratch );
										if ( corner.size() >= 3 ) spline_paveclip( corner, within, SPLINE_PAVE_BACK, scratch );
										if ( corner.size() >= 3 ) pieces.push_back( corner );
									}
								}
								pieces.erase( std::remove_if( pieces.begin(), pieces.end(), []( const std::vector<sSplinePaveCut>& p ) { return p.size() < 3; } ), pieces.end() );
							}
							// the tiles' length along the kerb's walk at the triangle's corners (a closed road's kept within half a loop
							// of each other: its loop is a whole number of tiles)
							const float* pU = side ? fu1.data() : fu0.data();
							float uTri[3] = { pU[ oi + tv[0] ], pU[ oi + tv[1] ], pU[ oi + tv[2] ] };
							for ( int j = 1; j < 3; j++ ) uTri[j] = spline_pavewrap( uTri[j], uTri[0], own.period[side] );
							// the tiles at the triangle's corners: this road's own, and in a strip the strip owner's straight along its
							// kerb (its kerb's length on the side facing them, not turned round a corner as a junction's are) and out
							// from its carriageway (not the outline, which a meeting rounds). A piece takes the strip's tiles where its
							// weight is past a half, cut there: the two roads' tiles can run opposite ways (round a fork's nose), and
							// blended they crowded into a smear
							const sSplinePaveRoad* pOwner = stripOwner >= 0 ? &roads[ nearRoads[ stripOwner ] ] : nullptr;
							const bool bOwnStrip = !pOwner && std::max( std::max( wOwned[0], wOwned[1] ), wOwned[2] ) >= 0.5f;
							// in a fill's block, its own paving where it has some (its fill, or the whole block with the pavements
							// round it), and the pavements and fill tiled as one on its grid
							const bool bBlockPaving = pBlock && pBlock->material >= 0 && (pass == 1 || pBlock->mode == SPLINE_FILLMODE_BLOCK);
							const bool bBlockGrid = pBlock && g_iSplineFillGrid;
							const float tile = bBlockPaving ? pBlock->tile : own.tile;
							float ownU[3], ownV[3], ownerU[3] = { 0, 0, 0 }, ownerV[3] = { 0, 0, 0 };
							for ( int j = 0; j < 3; j++ ) { ownU[j] = uTri[j] / tile; ownV[j] = Dv[j] / tile; }
							if ( bBlockGrid ) for ( int j = 0; j < 3; j++ ) spline_filltiles( *pBlock, tx[j], tz[j], tile, &ownU[j], &ownV[j] );
							// (as before, a fill's tiles square to the world)
							else if ( pass == 1 ) for ( int j = 0; j < 3; j++ ) { ownU[j] = tx[j] / tile; ownV[j] = tz[j] / tile; }
							if ( pOwner || bOwnStrip )
							{
								const int sk = pOwner ? stripOwner : ci;
								const sSplinePaveRoad& sr = roads[ nearRoads[ sk ] ];
								const size_t ow = (size_t)sk * N * N;
								const int ownerSide = pOwner ? (flat[ ow + tv[0] ] + flat[ ow + tv[1] ] + flat[ ow + tv[2] ] >= 0 ? 1 : 0) : side;
								const float* pKerb = ownerSide ? fk1.data() : fk0.data();
								float uOwner[3];
								for ( int j = 0; j < 3; j++ ) uOwner[j] = SPLINE_PAVE_WALK( ownerSide ) * pKerb[ ow + tv[j] ];
								for ( int j = 1; j < 3; j++ ) uOwner[j] = spline_pavewrap( uOwner[j], uOwner[0], sr.period[ ownerSide ] );
								for ( int j = 0; j < 3; j++ ) { ownerU[j] = uOwner[j] / sr.tile; ownerV[j] = fd[ ow + tv[j] ] / sr.tile; }
								if ( bBlockGrid ) for ( int j = 0; j < 3; j++ ) spline_filltiles( *pBlock, tx[j], tz[j], bBlockPaving ? pBlock->tile : sr.tile, &ownerU[j], &ownerV[j] );
								const float* pW = pOwner ? wStrip : wOwned;
								const float half[3] = { pW[0] - 0.5f, pW[1] - 0.5f, pW[2] - 0.5f };
								const float notHalf[3] = { -half[0], -half[1], -half[2] };
								if ( std::max( std::max( half[0], half[1] ), half[2] ) >= 0 )
								{
									const size_t had = pieces.size();
									for ( size_t pi = 0; pi < had; pi++ )
									{
										std::vector<sSplinePaveCut> taken = pieces[ pi ];
										spline_paveclip( taken, half, SPLINE_PAVE_SEAM, scratch );
										spline_paveclip( pieces[ pi ], notHalf, SPLINE_PAVE_SEAM, scratch );
										if ( taken.size() >= 3 ) { taken[0].edge |= 0x100; pieces.push_back( taken ); }
									}
									pieces.erase( std::remove_if( pieces.begin(), pieces.end(), []( const std::vector<sSplinePaveCut>& p ) { return p.size() < 3; } ), pieces.end() );
								}
							}
							for ( std::vector<sSplinePaveCut>& poly : pieces )
							{
								// the piece's corners: on the pavement's top, its tiles along the kerb and out from it
								const bool bOwnerTiles = (pOwner || bOwnStrip) && (poly[0].edge & 0x100);
								poly[0].edge &= ~0x100;
								const int m = bBlockPaving ? pBlock->material : bOwnerTiles && pOwner ? pOwner->material : own.material;
								const float* tileU = bOwnerTiles ? ownerU : ownU;
								const float* tileV = bOwnerTiles ? ownerV : ownV;
								const size_t count = poly.size();
								std::vector<float> P( count * 3 ), UV( count * 2 ), H( count ), S( count );
								float mx = 0, mz = 0;
								for ( size_t k = 0; k < count; k++ )
								{
									const float* b = poly[k].b;
									float x = 0, z = 0, D = 0, Hk = 0, K = 0, ks = 0, tu = 0, tvv = 0;
									for ( int j = 0; j < 3; j++ )
									{
										x += b[j] * tx[j]; z += b[j] * tz[j];
										D += b[j] * Dv[j]; Hk += b[j] * fH[ tv[j] ]; K += b[j] * fK[ tv[j] ];
										ks += b[j] * uTri[j];
										tu += b[j] * tileU[j]; tvv += b[j] * tileV[j];
									}
									P[ k * 3 + 0 ] = x;
									P[ k * 3 + 1 ] = Hk + K + SPLINE_PAVE_FALL * std::max( 0.0f, D );
									if ( pass == 1 )
									{
										// the pavement's surface at its width, turning into the fill's over SPLINE_FILL_BLEND
										const float band = Hk + K + SPLINE_PAVE_FALL * std::min( std::max( 0.0f, D ), own.width );
										const float tt = std::min( 1.0f, std::max( 0.0f, (D - own.width) / SPLINE_FILL_BLEND ) );
										P[ k * 3 + 1 ] = band + (spline_fillheight( *pFill, x, z ) - band) * tt;
									}
									P[ k * 3 + 2 ] = z;
									UV[ k * 2 + 0 ] = tu;
									UV[ k * 2 + 1 ] = tvv;
									H[k] = Hk;
									S[k] = ks;
									mx += x; mz += z;
								}
								mx /= count; mz /= count;
								const float up[3] = { 0, 1, 0 };
								for ( size_t k = 1; k + 1 < count; k++ ) emitTriangle( m, &P[0], &P[ k * 3 ], &P[ (k + 1) * 3 ], &UV[0], &UV[ k * 2 ], &UV[ (k + 1) * 2 ], up );
								if ( g_pSplinePaveDump && mx >= g_fSplinePaveDumpRect[0] && mx <= g_fSplinePaveDumpRect[2] && mz >= g_fSplinePaveDumpRect[1] && mz <= g_fSplinePaveDumpRect[3] )
								{
									for ( size_t k = 1; k + 1 < count; k++ )
									{
										const size_t c3[3] = { 0, k, k + 1 };
										fprintf( g_pSplinePaveDump, "T %d %d %d", own.si, m, side );
										for ( int j = 0; j < 3; j++ ) fprintf( g_pSplinePaveDump, " %.2f %.2f %.4f %.4f", P[ c3[j] * 3 ], P[ c3[j] * 3 + 2 ], UV[ c3[j] * 2 ], UV[ c3[j] * 2 + 1 ] );
										// the side by side weights at the grid triangle: its own strip's, and the strip it takes tiles from (and whose)
										// and the piece's pass (1 a fill's) and the fill whose block it is in (its spline, -1 none)
										fprintf( g_pSplinePaveDump, " %.2f %.2f %d %d %d %d\n", std::max( std::max( wOwned[0], wOwned[1] ), wOwned[2] ),
											std::max( std::max( wStrip[0], wStrip[1] ), wStrip[2] ), pOwner ? pOwner->si : -1, ownedWith, pass, pBlock ? pBlock->si : -1 );
									}
								}

								// its faces: the kerb's down to the road, the back's and a stop's down to the ground
								for ( size_t k = 0; k < count; k++ )
								{
									const int edge = poly[k].edge;
									if ( edge != SPLINE_PAVE_KERB && edge != SPLINE_PAVE_BACK && edge != SPLINE_PAVE_END ) continue;
									const size_t k2 = (k + 1) % count;
									const float* a = &P[ k * 3 ];
									const float* b = &P[ k2 * 3 ];
									float ex = b[0] - a[0], ez = b[2] - a[2];
									const float len = sqrtf( ex * ex + ez * ez );
									if ( len < 0.01f ) continue;
									// outward, away from the piece
									float nx = ez / len, nz = -ex / len;
									if ( nx * (mx - a[0]) + nz * (mz - a[2]) > 0 ) { nx = -nx; nz = -nz; }
									float bottom[2];
									for ( int j = 0; j < 2; j++ )
									{
										const float* q = j ? b : a;
										const size_t qk = j ? k2 : k;
										float ground = H[ qk ];
										if ( edge != SPLINE_PAVE_KERB && (!GGTerrain::GGTerrain_GetHeight( q[0], q[2], &ground, 1, 1 ) || ground != ground) ) ground = H[ qk ];
										bottom[j] = std::min( ground, q[1] ) - 2.0f;
									}
									const float a0[3] = { a[0], bottom[0], a[2] }, b0[3] = { b[0], bottom[1], b[2] };
									const float faceN[3] = { nx, 0, nz };
									const float uvA[2] = { S[k] / tile, 0 }, uvB[2] = { S[ k2 ] / tile, 0 };
									const float uvA0[2] = { uvA[0], (a[1] - bottom[0]) / tile }, uvB0[2] = { uvB[0], (b[1] - bottom[1]) / tile };
									emitTriangle( m, a, b, b0, uvA, uvB, uvB0, faceN );
									emitTriangle( m, a, b0, a0, uvA, uvB0, uvA0, faceN );
								}
							}
						}
					}
				}
			}
		}
	}

	// one mesh, a subset per material
	std::vector<float> allPos, allNor, allUV;
	std::vector<uint32_t> indices, counts;
	std::vector<uint64_t> subsetMaterials;
	for ( size_t m = 0; m < materials.size(); m++ )
	{
		const uint32_t first = (uint32_t)(allPos.size() / 3), verts = (uint32_t)(pos[m].size() / 3);
		if ( verts == 0 ) continue;
		allPos.insert( allPos.end(), pos[m].begin(), pos[m].end() );
		allNor.insert( allNor.end(), nor[m].begin(), nor[m].end() );
		allUV.insert( allUV.end(), uv[m].begin(), uv[m].end() );
		for ( uint32_t i = 0; i < verts; i++ ) indices.push_back( first + i );
		counts.push_back( verts );
		subsetMaterials.push_back( materials[m] );
	}
	if ( indices.empty() ) return 0;
	triangles = allPos;
	return WickedCall_CreateCodeMesh( allPos.data(), allNor.data(), allUV.data(), (uint32_t)(allPos.size() / 3), indices.data(), counts.data(), subsetMaterials.data(), (uint32_t)counts.size(), false );
}

// The ground out to the kerb. Under a pavement and in front of its kerb the ground is the road's, as its carriageway is:
// a negative Kerb Offset's strip along a road, and at a junction the fillet between the straight carriageways and the kerb
// turned on the Corner Radius, lie on no road's carriageway (each is measured square from its own centre line), so the
// bake left them the ground's and the grass showed between the road and the kerb. After a group's bake every texel inside
// the kerb's outline as the pavements' build draws it (spline_paveoutlineat) and on no carriageway is made the nearest
// road's: flat at its surface (as under a pavement), its material, the grass cleared, recorded as its carriageway so it
// is put back with it and kept from a later road's shoulders
static void spline_bakekerbs( const std::vector<char>& in, std::unordered_set<uint32_t>& protectedTexels, float* pBounds )
{
	float* pH = GGTerrain::GGTerrain_GetHeightEditMap();
	uint8_t* pT = GGTerrain::GGTerrain_GetHeightEditTypeMap();
	uint8_t* pM = GGTerrain::GGTerrain_GetMaterialMap();
	uint8_t* pG = GGGrass::GGGrass_GetGrassMap();
	const float E = GGTerrain::GGTerrain_GetEditableSize();
	if ( !pH || !pT || E <= 0 ) return;
	const float texel = E * 2.0f / SPLINE_MAP_SIZE;

	// the area: the roads baked now that have pavements, out to their kerbs' corners; the reach as the pavements' build has it
	float area[4] = { FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX };
	float reach = 0;
	for ( size_t si = 0; si < g_Splines.size(); si++ )
	{
		const sSpline& s = g_Splines[ si ];
		if ( s.kind != SPLINE_KIND_ROAD || s.nodes.size() < 2 || s.road.width <= 0 || !spline_pavesides( s ) ) continue;
		const float out = std::max( 0.0f, s.road.paveRadius ) + std::max( 0.0f, -s.road.paveInset );
		reach = std::max( reach, s.road.paveWidth + out );
		if ( !in[ si ] ) continue;
		float b[4];
		spline_bounds( s, s.road.width * 0.5f + out + texel * 2.0f, b );
		area[0] = std::min( area[0], b[0] ); area[1] = std::min( area[1], b[1] );
		area[2] = std::max( area[2], b[2] ); area[3] = std::max( area[3], b[3] );
	}
	if ( area[0] > area[2] ) return;
	reach += SPLINE_PAVE_STEP * 2.0f;

	// the roads near it, which of them meet, and their corners
	std::vector<sSplinePaveRoad> roads;
	for ( int si = 0; si < (int)g_Splines.size(); si++ )
	{
		const sSpline& s = g_Splines[ si ];
		if ( s.kind != SPLINE_KIND_ROAD || s.nodes.size() < 2 || s.road.width <= 0 ) continue;
		float b[4];
		spline_bounds( s, s.road.width * 0.5f + reach, b );
		if ( !spline_overlap( b, area ) ) continue;
		sSplinePaveRoad pr;
		spline_paveroad( si, pr );
		if ( pr.x.size() >= 2 ) roads.push_back( std::move( pr ) );
	}
	if ( roads.empty() ) return;
	std::vector<char> meets;
	spline_pavemeets( roads, meets );
	std::vector<sSplinePaveCorner> corners;
	spline_pavejoins( roads, meets, corners );

	// the texels, a pavement chunk's rectangle at a time (its near roads and corners gathered once)
	const float size = SPLINE_PAVE_STEP * SPLINE_PAVE_CELLS;
	std::vector<int> nearRoads, nearIndex;
	std::vector<std::vector<int>> segs;
	std::vector<const sSplinePaveCorner*> nearCorners;
	std::vector<sSplinePaveNear> nears;
	const int cx0 = (int)floorf( area[0] / size ), cz0 = (int)floorf( area[1] / size );
	const int cx1 = (int)floorf( area[2] / size ), cz1 = (int)floorf( area[3] / size );
	for ( int cz = cz0; cz <= cz1; cz++ )
	{
		for ( int cx = cx0; cx <= cx1; cx++ )
		{
			const float rect[4] = { cx * size, cz * size, (cx + 1) * size, (cz + 1) * size };
			if ( !spline_paveroadsnear( roads, corners, rect, reach, nearRoads, nearIndex, segs, nearCorners, nullptr ) ) continue;
			const int C = (int)nearRoads.size();
			const int ix0 = std::max( 0, (int)ceilf( (rect[0] / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE ) );
			const int iz0 = std::max( 0, (int)ceilf( (rect[1] / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE ) );
			const int ix1 = std::min( SPLINE_MAP_SIZE - 1, (int)ceilf( (rect[2] / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE ) - 1 );
			const int iz1 = std::min( SPLINE_MAP_SIZE - 1, (int)ceilf( (rect[3] / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE ) - 1 );
			for ( int iz = iz0; iz <= iz1; iz++ )
			{
				for ( int ix = ix0; ix <= ix1; ix++ )
				{
					const uint32_t key = (uint32_t)iz * SPLINE_MAP_SIZE + (uint32_t)ix;
					if ( protectedTexels.count( key ) ) continue;
					const float wx = ((float)ix / SPLINE_MAP_SIZE * 2.0f - 1.0f) * E;
					const float wz = ((float)iz / SPLINE_MAP_SIZE * 2.0f - 1.0f) * E;
					int arg = -1;
					const float D = spline_paveoutlineat( roads, nearRoads, segs, meets, nearCorners.data(), nearCorners.size(), reach, wx, wz, nears, &arg );
					if ( arg < 0 || D > 0 ) continue;
					// on no carriageway (the bake made those): outside every road's own width
					bool bCore = false;
					for ( int c = 0; c < C && !bCore; c++ )
					{
						const sSplinePaveRoad& pr = roads[ nearRoads[c] ];
						if ( nears[c].d + pr.halfWidth <= spline_carriage( g_Splines[ pr.si ].road ) * 0.5f ) bCore = true;
					}
					if ( bCore ) continue;
					// the nearest road's, one baked now: its surface there from its baked centre line, less the crown as under a pavement
					const sSplinePaveRoad& pr = roads[ nearRoads[ arg ] ];
					if ( !in[ pr.si ] ) continue;
					sSpline& sp = g_Splines[ pr.si ];
					float best2 = FLT_MAX, h = 0;
					for ( const sSplineBakeSample& b : sp.bakedLine )
					{
						const float dx = b.x - wx, dz = b.z - wz, d2 = dx * dx + dz * dz;
						if ( d2 < best2 ) { best2 = d2; h = b.h; }
					}
					if ( best2 == FLT_MAX ) continue;
					h -= sp.road.crown;
					const uint32_t hIndex = (SPLINE_MAP_SIZE - 1 - iz) * SPLINE_MAP_SIZE + ix;
					sSplineBakeTexel b;
					b.x = (uint16_t)ix;
					b.z = (uint16_t)iz;
					b.heightBefore = pH[ hIndex ];
					b.typeBefore = pT[ hIndex ];
					b.matBefore = pM ? pM[ key ] : 0;
					b.grassBefore = pG ? pG[ key ] : 0;
					pH[ hIndex ] = GGTerrain::GGTerrain_HeightToEdit( h );
					pT[ hIndex ] = 1;
					b.flags = SPLINE_TEXEL_CARRIAGEWAY | SPLINE_TEXEL_HEIGHT;
					if ( pM && sp.road.material > 0 ) { pM[ key ] = (uint8_t)sp.road.material; b.flags |= SPLINE_TEXEL_MATERIAL; }
					if ( pG ) { pG[ key ] &= 0x80; b.flags |= SPLINE_TEXEL_GRASS; }
					b.heightAfter = pH[ hIndex ];
					b.typeAfter = pT[ hIndex ];
					b.matAfter = pM ? pM[ key ] : 0;
					b.grassAfter = pG ? pG[ key ] : 0;
					sp.baked.push_back( b );
					protectedTexels.insert( key );
					spline_texelbounds( ix, iz, pBounds );
				}
			}
		}
	}
}

// what a road's pavements, or those it cuts, are built from: its line and width, its pavements' settings, its bake
static uint64_t spline_pavesignature( const sSpline& s )
{
	const sSplineRoad& r = s.road;
	uint64_t h = spline_markingshape( s );
	h = spline_hashmix( h, &r.paveSides, sizeof(r.paveSides) );
	if ( !r.carriageway || r.paveFill ) { const int cf[2] = { r.carriageway, r.paveFill }; h = spline_hashmix( h, cf, sizeof(cf) ); }
	if ( r.paveFill ) h = spline_fillsignature( r, h );
	if ( spline_pavesides( s ) )
	{
		const float f[5] = { r.paveWidth, r.paveKerb, r.paveRadius, r.paveTileSize, r.paveInset };
		h = spline_hashmix( h, f, sizeof(f) );
		for ( const sSplineNode& node : s.nodes ) h = spline_hashmix( h, &node.segPave, sizeof(node.segPave) );
		h = spline_hashmix( h, r.paveColour, strlen( r.paveColour ) );
		h = spline_hashmix( h, r.paveNormal, strlen( r.paveNormal ) );
		h = spline_hashmix( h, r.paveSurface, strlen( r.paveSurface ) );
	}
	h = spline_hashmix( h, &s.bakedSignature, sizeof(s.bakedSignature) );
	h = spline_hashmix( h, &s.bakeCount, sizeof(s.bakeCount) );
	return h ? h : 1;
}

static int64_t spline_pavechunkkey( int cx, int cz )
{
	return ((int64_t)cx << 32) | (uint32_t)cz;
}

// the top of the pavements' surface (theirs and the fills', the spline tool's own meshes) straight down at x z: the highest
// below yFrom and above yTo
static bool spline_pavetopat( float x, float z, float yFrom, float yTo, float* pY )
{
	const float size = SPLINE_PAVE_STEP * SPLINE_PAVE_CELLS;
	auto it = g_SplinePaveChunks.find( spline_pavechunkkey( (int)floorf( x / size ), (int)floorf( z / size ) ) );
	if ( it == g_SplinePaveChunks.end() ) return false;
	const std::vector<float>& v = it->second.triangles;
	bool bHit = false;
	float best = yTo;
	for ( size_t i = 0; i + 8 < v.size(); i += 9 )
	{
		const float ax = v[i], az = v[i+2], bx = v[i+3], bz = v[i+5], cx = v[i+6], cz = v[i+8];
		if ( x < std::min( ax, std::min( bx, cx ) ) || x > std::max( ax, std::max( bx, cx ) ) ) continue;
		if ( z < std::min( az, std::min( bz, cz ) ) || z > std::max( az, std::max( bz, cz ) ) ) continue;
		const float d = (bz - cz) * (ax - cx) + (cx - bx) * (az - cz);
		if ( fabsf( d ) < 0.001f ) continue; // upright: a kerb's face
		const float u = ((bz - cz) * (x - cx) + (cx - bx) * (z - cz)) / d;
		const float w = ((cz - az) * (x - cx) + (ax - cx) * (z - cz)) / d;
		if ( u < 0 || w < 0 || u + w > 1 ) continue;
		const float y = u * v[i+1] + w * v[i+4] + (1 - u - w) * v[i+7];
		if ( y <= yFrom && y > best ) { best = y; bHit = true; }
	}
	if ( bHit ) *pY = best;
	return bHit;
}

// the floor at x z for the editor's find floor (Enter, and an entity dropped to the ground): the terrain, or a pavement or
// fill on it (no entity's mesh, so the entity scan doesn't meet it)
// the terrain's height at x z from its height data (1: GGTerrain_GetHeight's accurate read, the same wherever the camera is),
// or from the LOD chunks round the camera (0, as before: at Noi Bai, 40,000 units from the camera, 4 units high on its
// slopes); 1 by default since 2026-11-25; harness SET_FLOORACCURATE
int g_iSplineFloorAccurate = 1;
float spline_terrainheight( float x, float z )
{
	float h = 0;
	if ( g_iSplineFloorAccurate && GGTerrain::GGTerrain_GetHeight( x, z, &h, 1 ) ) return h;
	return BT_GetGroundHeight( 0, x, z );
}

static float spline_floorover( float x, float z, float ground )
{
	float top = 0;
	if ( spline_pavetopat( x, z, ground + 500.0f, ground - 1.0f, &top ) && top > ground ) return top;
	return ground;
}

float spline_floorheight( float x, float z )
{
	return spline_floorover( x, z, spline_terrainheight( x, z ) );
}

// the same from the LOD chunks round the camera, for the editor's callers every frame while an entity is dragged (the drop
// to the ground and the never-below-the-floor clamp), where the entity is in front of the camera
float spline_floorheight_fast( float x, float z )
{
	return spline_floorover( x, z, BT_GetGroundHeight( 0, x, z ) );
}

// the roads a fill's grid is measured from (all of them, with their meetings and corners), and the roads near each
// pavement chunk's rectangle, gathered once
struct sSplineFillNear
{
	std::vector<int> nearRoads, nearIndex;
	std::vector<std::vector<int>> segs;
	std::vector<const sSplinePaveCorner*> nearCorners;
};
struct sSplineFillField
{
	std::vector<sSplinePaveRoad> roads;
	std::vector<char> meets;
	std::vector<sSplinePaveCorner> corners;
	float reach = 0;
	std::unordered_map<int64_t, sSplineFillNear> nearby;
	std::vector<sSplinePaveNear> nears;
};

// the kerb outline's distance at a point (FLT_MAX with no road near), and the nearest road's pavement width, the
// pavements' surface and kerb (blended from the roads nearest, as the pavements' build blends them) and its paint
static void spline_fillpoint( sSplineFillField& ff, float px, float pz, float* pD, float* pW, float* pH, float* pK, int* pMat, float* pGX, float* pGZ )
{
	*pD = FLT_MAX; *pW = 0; *pH = 0; *pK = 0; *pMat = 0; *pGX = 0; *pGZ = 0;
	const float size = SPLINE_PAVE_STEP * SPLINE_PAVE_CELLS;
	const int cx = (int)floorf( px / size ), cz = (int)floorf( pz / size );
	const int64_t key = spline_pavechunkkey( cx, cz );
	auto it = ff.nearby.find( key );
	if ( it == ff.nearby.end() )
	{
		const float rect[4] = { cx * size, cz * size, (cx + 1) * size, (cz + 1) * size };
		sSplineFillNear nb;
		spline_paveroadsnear( ff.roads, ff.corners, rect, ff.reach, nb.nearRoads, nb.nearIndex, nb.segs, nb.nearCorners, nullptr );
		it = ff.nearby.emplace( key, std::move( nb ) ).first;
	}
	const sSplineFillNear& nb = it->second;
	if ( nb.nearRoads.empty() ) return;
	int arg = -1;
	const float D = spline_paveoutlineat( ff.roads, nb.nearRoads, nb.segs, ff.meets, nb.nearCorners.data(), nb.nearCorners.size(), ff.reach, px, pz, ff.nears, &arg );
	if ( arg < 0 ) return;
	const float dMin = ff.nears[ arg ].d;
	float wSum = 0, hSum = 0, kSum = 0, kW = 0;
	for ( size_t c = 0; c < nb.nearRoads.size(); c++ )
	{
		const float d = ff.nears[c].d;
		if ( d - dMin > SPLINE_PAVE_BLEND * 8.0f ) continue;
		const float w = expf( -(d - dMin) / SPLINE_PAVE_BLEND );
		wSum += w;
		hSum += w * ff.nears[c].h;
		if ( ff.roads[ nb.nearRoads[c] ].sides ) { kW += w; kSum += w * ff.roads[ nb.nearRoads[c] ].kerb; }
	}
	const sSplinePaveRoad& pr = ff.roads[ nb.nearRoads[ arg ] ];
	*pD = D;
	*pW = pr.sides ? pr.width : 0.0f;
	*pH = wSum > 0 ? hSum / wSum : ff.nears[ arg ].h;
	*pK = kW > 0 ? kSum / kW : 0.0f;
	*pMat = g_Splines[ pr.si ].road.material;
	*pGX = ff.nears[ arg ].gx;
	*pGZ = ff.nears[ arg ].gz;
}

// a fill's grid made: its cells' fields, the top (the pavements' surface where a cell is outside or within a step of a
// pavement's width, Laplace's surface over the rest by successive over-relaxation) and how far each cell inside is from
// the pavements round it
static void spline_fillsolve( sSplineFill& f )
{
	const size_t N = (size_t)f.nx * f.nz;
	f.Y.assign( N, 0.0f );
	f.dist.assign( N, FLT_MAX );
	std::vector<char> fixed( N, 0 );
	double sum = 0;
	int count = 0;
	f.cells = 0;
	f.maxW = 0;
	for ( size_t c = 0; c < N; c++ )
	{
		if ( f.in[c] ) { f.cells++; f.maxW = std::max( f.maxW, f.W[c] ); }
		if ( f.D[c] == FLT_MAX ) continue;
		if ( !f.in[c] || f.D[c] <= f.W[c] + SPLINE_FILL_STEP )
		{
			fixed[c] = 1;
			f.Y[c] = f.H[c] + f.K[c] + SPLINE_PAVE_FALL * std::min( std::max( 0.0f, f.D[c] ), f.W[c] );
			sum += f.Y[c];
			count++;
		}
	}
	const float mean = count ? (float)(sum / count) : 0.0f;
	for ( size_t c = 0; c < N; c++ ) if ( !fixed[c] ) f.Y[c] = mean;
	for ( int iter = 0; iter < 800; iter++ )
	{
		float change = 0;
		for ( int iz = 0; iz < f.nz; iz++ )
		{
			for ( int ix = 0; ix < f.nx; ix++ )
			{
				const size_t c = (size_t)iz * f.nx + ix;
				if ( fixed[c] ) continue;
				float s = 0;
				int k = 0;
				if ( ix > 0 ) { s += f.Y[ c - 1 ]; k++; }
				if ( ix + 1 < f.nx ) { s += f.Y[ c + 1 ]; k++; }
				if ( iz > 0 ) { s += f.Y[ c - f.nx ]; k++; }
				if ( iz + 1 < f.nz ) { s += f.Y[ c + f.nx ]; k++; }
				const float step = 1.85f * (s / k - f.Y[c]);
				f.Y[c] += step;
				change = std::max( change, fabsf( step ) );
			}
		}
		if ( change < 0.01f ) break;
	}
	std::vector<size_t> queue;
	for ( size_t c = 0; c < N; c++ ) if ( f.in[c] && f.D[c] <= f.W[c] + SPLINE_FILL_STEP ) { f.dist[c] = 0; queue.push_back( c ); }
	for ( size_t q = 0; q < queue.size(); q++ )
	{
		const size_t c = queue[q];
		const int ix = (int)(c % f.nx), iz = (int)(c / f.nx);
		const size_t nb[4] = { ix > 0 ? c - 1 : c, ix + 1 < f.nx ? c + 1 : c, iz > 0 ? c - f.nx : c, iz + 1 < f.nz ? c + f.nx : c };
		for ( size_t n : nb ) if ( n != c && f.in[n] && f.dist[n] == FLT_MAX ) { f.dist[n] = f.dist[c] + SPLINE_FILL_STEP; queue.push_back( n ); }
	}
	f.maxDist = 0;
	for ( size_t c = 0; c < N; c++ ) if ( f.in[c] && f.dist[c] != FLT_MAX ) f.maxDist = std::max( f.maxDist, f.dist[c] );
	for ( size_t c = 0; c < N; c++ ) if ( f.in[c] && f.dist[c] == FLT_MAX ) f.dist[c] = f.maxDist;
	f.bounds[0] = f.x0;
	f.bounds[1] = f.z0;
	f.bounds[2] = f.x0 + (f.nx - 1) * SPLINE_FILL_STEP;
	f.bounds[3] = f.z0 + (f.nz - 1) * SPLINE_FILL_STEP;
}

// a fill's grid square to its longest side: the way across its edge (each cell inside within a step of a pavement's back,
// by the way from its nearest road, so a side counts by its length) most common to a degree, then of the kerb lines that
// way the one with the most edge along it; the tiles start on that kerb (its first row whole) at its first corner
static void spline_filllay( sSplineFill& f )
{
	f.longAx = 1; f.longAz = 0; f.longOx = 0; f.longOz = 0;
	const size_t N = (size_t)f.nx * f.nz;
	if ( f.GX.size() != N || f.dist.size() != N ) return;
	float hist[180] = {};
	std::vector<size_t> edge;
	for ( size_t c = 0; c < N; c++ )
	{
		if ( !f.in[c] || f.dist[c] != 0 || f.D[c] == FLT_MAX ) continue;
		if ( f.GX[c] * f.GX[c] + f.GZ[c] * f.GZ[c] < 0.25f ) continue;
		const float a = fmodf( atan2f( f.GZ[c], f.GX[c] ) * 57.29578f + 360.0f, 180.0f );
		hist[ std::min( 179, std::max( 0, (int)a ) ) ] += 1.0f;
		edge.push_back( c );
	}
	if ( edge.empty() ) return;
	int best = 0;
	float bestW = -1.0f;
	for ( int b = 0; b < 180; b++ )
	{
		float w = 0;
		for ( int k = -3; k <= 3; k++ ) w += hist[ (b + k + 180) % 180 ];
		if ( w > bestW ) { bestW = w; best = b; }
	}
	// the way across, averaged over the edge within 5 degrees of it (as doubled angles, so 179 and 1 agree)
	double sx = 0, sz = 0;
	std::vector<size_t> side;
	for ( size_t c : edge )
	{
		const float a = atan2f( f.GZ[c], f.GX[c] ) * 57.29578f;
		float d = fmodf( a - ((float)best + 0.5f) + 720.0f, 180.0f );
		if ( d > 90.0f ) d -= 180.0f;
		if ( fabsf( d ) > 5.0f ) continue;
		const float a2 = atan2f( f.GZ[c], f.GX[c] ) * 2.0f;
		sx += cos( a2 );
		sz += sin( a2 );
		side.push_back( c );
	}
	if ( side.empty() ) return;
	const float across = 0.5f * (float)atan2( sz, sx );
	float nx = cosf( across ), nz = sinf( across );
	// each such cell's kerb point (back toward its road by the outline's distance), how far across, in 10 unit bins
	std::unordered_map<int, float> bins;
	std::vector<float> o( side.size() ), kx( side.size() ), kz( side.size() );
	for ( size_t k = 0; k < side.size(); k++ )
	{
		const size_t c = side[k];
		const float x = f.x0 + (float)(c % f.nx) * SPLINE_FILL_STEP, z = f.z0 + (float)(c / f.nx) * SPLINE_FILL_STEP;
		const float gl = sqrtf( f.GX[c] * f.GX[c] + f.GZ[c] * f.GZ[c] );
		kx[k] = x - f.GX[c] / gl * f.D[c];
		kz[k] = z - f.GZ[c] / gl * f.D[c];
		o[k] = kx[k] * nx + kz[k] * nz;
		bins[ (int)floorf( o[k] / 10.0f ) ] += 1.0f;
	}
	int line = 0;
	float lineW = -1.0f;
	for ( const auto& b : bins )
	{
		float w = 0;
		for ( int k = -2; k <= 2; k++ ) { auto it = bins.find( b.first + k ); if ( it != bins.end() ) w += it->second; }
		if ( w > lineW || (w == lineW && b.first < line) ) { lineW = w; line = b.first; }
	}
	// that kerb's cells: where its line lies across, which way the block is from it, and its first corner along it
	double oSum = 0, inward = 0;
	int count = 0;
	for ( size_t k = 0; k < side.size(); k++ )
	{
		if ( fabsf( o[k] - ((float)line + 0.5f) * 10.0f ) > 25.0f ) continue;
		oSum += o[k];
		inward += f.GX[ side[k] ] * nx + f.GZ[ side[k] ] * nz;
		count++;
	}
	if ( count == 0 ) return;
	float oLine = (float)(oSum / count);
	if ( inward < 0 ) { nx = -nx; nz = -nz; oLine = -oLine; }
	// along it: across turned a right angle back from z (across = along turned toward z)
	const float ax = nz, az = -nx;
	float uMin = FLT_MAX;
	for ( size_t k = 0; k < side.size(); k++ )
	{
		const float ok = kx[k] * nx + kz[k] * nz;
		if ( fabsf( ok - oLine ) > 25.0f ) continue;
		uMin = std::min( uMin, kx[k] * ax + kz[k] * az );
	}
	f.longAx = ax;
	f.longAz = az;
	f.longOx = ax * uMin + nx * oLine;
	f.longOz = az * uMin + nz * oLine;
}

// the cells of a grid not yet measured, measured (outside the fill)
static void spline_fillgrid( sSplineFillField& ff, sSplineFill& f, const std::unordered_map<int64_t, size_t>* pDone, const std::vector<float>* pDoneFields )
{
	const size_t N = (size_t)f.nx * f.nz;
	f.D.assign( N, FLT_MAX ); f.W.assign( N, 0.0f ); f.H.assign( N, 0.0f ); f.K.assign( N, 0.0f ); f.mat.assign( N, 0 );
	f.GX.assign( N, 0.0f ); f.GZ.assign( N, 0.0f );
	if ( f.in.size() != N ) f.in.assign( N, 0 );
	for ( int iz = 0; iz < f.nz; iz++ )
	{
		for ( int ix = 0; ix < f.nx; ix++ )
		{
			const size_t c = (size_t)iz * f.nx + ix;
			const float px = f.x0 + ix * SPLINE_FILL_STEP, pz = f.z0 + iz * SPLINE_FILL_STEP;
			if ( pDone )
			{
				const int gx = (int)floorf( px / SPLINE_FILL_STEP + 0.5f ), gz = (int)floorf( pz / SPLINE_FILL_STEP + 0.5f );
				auto it = pDone->find( ((int64_t)gx << 32) | (uint32_t)gz );
				if ( it != pDone->end() )
				{
					const float* v = &(*pDoneFields)[ it->second * 7 ];
					f.D[c] = v[0]; f.W[c] = v[1]; f.H[c] = v[2]; f.K[c] = v[3]; f.mat[c] = (int)v[4]; f.GX[c] = v[5]; f.GZ[c] = v[6];
					continue;
				}
			}
			spline_fillpoint( ff, px, pz, &f.D[c], &f.W[c], &f.H[c], &f.K[c], &f.mat[c], &f.GX[c], &f.GZ[c] );
		}
	}
}

// a Fill Block's cells: every point of the grid reached from its point without crossing a carriageway or a kerb-only
// road's line (the outline's distance under three quarters of a step), none if that spreads past SPLINE_FILL_MAXCELLS
static void spline_fillflood( sSplineFillField& ff, sSplineFill& f, float sx, float sz )
{
	const float S = SPLINE_FILL_STEP;
	std::unordered_map<int64_t, size_t> done;
	std::vector<float> fields;
	std::vector<std::pair<int, int>> queue;
	std::vector<char> inside;
	auto key = []( int x, int z ) { return ((int64_t)x << 32) | (uint32_t)z; };
	auto visit = [&]( int x, int z )
	{
		if ( done.count( key( x, z ) ) ) return;
		float D, W, H, K, GX, GZ;
		int mat;
		spline_fillpoint( ff, x * S, z * S, &D, &W, &H, &K, &mat, &GX, &GZ );
		done[ key( x, z ) ] = fields.size() / 7;
		const float v[7] = { D, W, H, K, (float)mat, GX, GZ };
		fields.insert( fields.end(), v, v + 7 );
		const bool bIn = D >= S * 0.75f;
		inside.push_back( bIn ? 1 : 0 );
		if ( bIn ) queue.push_back( { x, z } );
	};
	const int x0 = (int)floorf( sx / S + 0.5f ), z0 = (int)floorf( sz / S + 0.5f );
	visit( x0, z0 );
	int minX = x0, minZ = z0, maxX = x0, maxZ = z0;
	for ( size_t q = 0; q < queue.size(); q++ )
	{
		if ( queue.size() > SPLINE_FILL_MAXCELLS ) { f.bOpen = true; return; }
		const int x = queue[q].first, z = queue[q].second;
		minX = std::min( minX, x ); maxX = std::max( maxX, x );
		minZ = std::min( minZ, z ); maxZ = std::max( maxZ, z );
		visit( x - 1, z ); visit( x + 1, z ); visit( x, z - 1 ); visit( x, z + 1 );
	}
	if ( queue.empty() ) { f.bOpen = true; return; }
	f.x0 = (minX - 2) * S;
	f.z0 = (minZ - 2) * S;
	f.nx = maxX - minX + 5;
	f.nz = maxZ - minZ + 5;
	f.in.assign( (size_t)f.nx * f.nz, 0 );
	for ( const auto& cell : queue ) f.in[ (size_t)(cell.second - minZ + 2) * f.nx + (cell.first - minX + 2) ] = 1;
	spline_fillgrid( ff, f, &done, &fields );
}

// a Paved Area's cells: inside its closed road's centre line and off its kerb's line
static void spline_fillloop( sSplineFillField& ff, sSplineFill& f, const sSplinePaveRoad& pr )
{
	const float S = SPLINE_FILL_STEP;
	float b[4] = { FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX };
	for ( size_t k = 0; k < pr.x.size(); k++ )
	{
		b[0] = std::min( b[0], pr.x[k] ); b[1] = std::min( b[1], pr.z[k] );
		b[2] = std::max( b[2], pr.x[k] ); b[3] = std::max( b[3], pr.z[k] );
	}
	f.x0 = (floorf( b[0] / S ) - 2) * S;
	f.z0 = (floorf( b[1] / S ) - 2) * S;
	f.nx = (int)((b[2] - f.x0) / S) + 4;
	f.nz = (int)((b[3] - f.z0) / S) + 4;
	if ( (size_t)f.nx * f.nz > (size_t)SPLINE_FILL_MAXCELLS * 2 ) { f.bOpen = true; return; }
	f.in.assign( (size_t)f.nx * f.nz, 0 );
	spline_fillgrid( ff, f, nullptr, nullptr );
	const size_t n = pr.x.size();
	for ( int iz = 0; iz < f.nz; iz++ )
	{
		for ( int ix = 0; ix < f.nx; ix++ )
		{
			const float px = f.x0 + ix * S, pz = f.z0 + iz * S;
			bool bInside = false;
			for ( size_t i = 0, j = n - 1; i < n; j = i++ )
			{
				if ( (pr.z[i] > pz) != (pr.z[j] > pz) && px < (pr.x[j] - pr.x[i]) * (pz - pr.z[i]) / (pr.z[j] - pr.z[i]) + pr.x[i] ) bInside = !bInside;
			}
			const size_t c = (size_t)iz * f.nx + ix;
			f.in[c] = bInside && f.D[c] >= S * 0.75f ? 1 : 0;
		}
	}
}

// the fills made again where a road or a fill's point changed (bForce: whatever changed, after a bake)
static void spline_fillregions( bool bForce )
{
	uint64_t h = 0xcbf29ce484222325ULL;
	bool bAny = false;
	for ( const sSpline& s : g_Splines )
	{
		if ( s.kind == SPLINE_KIND_ROAD )
		{
			const uint64_t sig = spline_pavesignature( s );
			h = spline_hashmix( h, &s.id, sizeof(s.id) );
			h = spline_hashmix( h, &sig, sizeof(sig) );
			if ( spline_isfillloop( s ) ) bAny = true;
		}
		else if ( s.kind == SPLINE_KIND_FILL && !s.nodes.empty() )
		{
			const float p[2] = { s.nodes[0].x, s.nodes[0].z };
			h = spline_hashmix( h, &s.id, sizeof(s.id) );
			h = spline_hashmix( h, p, sizeof(p) );
			h = spline_fillsignature( s.road, h );
			bAny = true;
		}
	}
	h = spline_hashmix( h, &g_iSplineFillGrid, sizeof(g_iSplineFillGrid) );
	if ( !bForce && h == g_SplineFillsFor ) return;
	g_SplineFillsFor = h;
	g_SplineFills.clear();
	if ( !bAny ) return;
	sSplineFillField ff;
	for ( int si = 0; si < (int)g_Splines.size(); si++ )
	{
		const sSpline& s = g_Splines[ si ];
		if ( s.kind != SPLINE_KIND_ROAD || s.nodes.size() < 2 || s.road.width <= 0 ) continue;
		sSplinePaveRoad pr;
		spline_paveroad( si, pr );
		if ( pr.x.size() < 2 ) continue;
		if ( pr.sides ) ff.reach = std::max( ff.reach, s.road.paveWidth + std::max( 0.0f, s.road.paveRadius ) + std::max( 0.0f, -s.road.paveInset ) );
		ff.roads.push_back( std::move( pr ) );
	}
	ff.reach += SPLINE_PAVE_STEP * 2.0f;
	spline_pavemeets( ff.roads, ff.meets );
	spline_pavejoins( ff.roads, ff.meets, ff.corners );
	for ( int si = 0; si < (int)g_Splines.size(); si++ )
	{
		const sSpline& s = g_Splines[ si ];
		sSplineFill f;
		f.si = si;
		if ( s.kind == SPLINE_KIND_FILL && !s.nodes.empty() ) spline_fillflood( ff, f, s.nodes[0].x, s.nodes[0].z );
		else if ( spline_isfillloop( s ) )
		{
			const sSplinePaveRoad* pLoop = nullptr;
			for ( const sSplinePaveRoad& pr : ff.roads ) if ( pr.si == si ) pLoop = &pr;
			if ( !pLoop ) continue;
			spline_fillloop( ff, f, *pLoop );
		}
		else continue;
		if ( !f.bOpen && f.nx >= 2 && f.nz >= 2 ) { spline_fillsolve( f ); spline_filllay( f ); }
		else f.cells = 0;
		g_SplineFills.push_back( std::move( f ) );
	}
}

// after a group's bake, the ground under each fill baked now: flat just under its paving, the nearest road's paint, the
// grass cleared and the trees hidden (not those kept from roads), recorded as the fill's spline's (a Fill Block's, or a
// Paved Area's road's) carriageway; not under a pavement, whose ground the road's own bake made
static void spline_bakefills( const std::vector<char>& in, std::unordered_set<uint32_t>& protectedTexels, float* pBounds )
{
	bool bAny = false;
	for ( size_t si = 0; si < g_Splines.size(); si++ ) if ( in[ si ] && (g_Splines[ si ].kind == SPLINE_KIND_FILL || spline_isfillloop( g_Splines[ si ] )) ) bAny = true;
	if ( !bAny ) return;
	spline_fillregions( true );
	float* pH = GGTerrain::GGTerrain_GetHeightEditMap();
	uint8_t* pT = GGTerrain::GGTerrain_GetHeightEditTypeMap();
	uint8_t* pM = GGTerrain::GGTerrain_GetMaterialMap();
	uint8_t* pG = GGGrass::GGGrass_GetGrassMap();
	const float E = GGTerrain::GGTerrain_GetEditableSize();
	if ( !pH || !pT || E <= 0 ) return;
	const float texel = E * 2.0f / SPLINE_MAP_SIZE;
	auto toTexel = [E]( float v ) { return (v / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE; };
	for ( const sSplineFill& f : g_SplineFills )
	{
		if ( f.si < 0 || f.si >= (int)in.size() || !in[ f.si ] || f.bOpen || f.cells == 0 ) continue;
		sSpline& sp = g_Splines[ f.si ];
		const int ix0 = std::max( 0, (int)ceilf( toTexel( f.bounds[0] ) ) ), iz0 = std::max( 0, (int)ceilf( toTexel( f.bounds[1] ) ) );
		const int ix1 = std::min( SPLINE_MAP_SIZE - 1, (int)floorf( toTexel( f.bounds[2] ) ) ), iz1 = std::min( SPLINE_MAP_SIZE - 1, (int)floorf( toTexel( f.bounds[3] ) ) );
		for ( int iz = iz0; iz <= iz1; iz++ )
		{
			for ( int ix = ix0; ix <= ix1; ix++ )
			{
				const uint32_t key = (uint32_t)iz * SPLINE_MAP_SIZE + (uint32_t)ix;
				if ( protectedTexels.count( key ) ) continue;
				const float wx = ((float)ix / SPLINE_MAP_SIZE * 2.0f - 1.0f) * E;
				const float wz = ((float)iz / SPLINE_MAP_SIZE * 2.0f - 1.0f) * E;
				const int gx = (int)floorf( (wx - f.x0) / SPLINE_FILL_STEP + 0.5f ), gz = (int)floorf( (wz - f.z0) / SPLINE_FILL_STEP + 0.5f );
				if ( gx < 0 || gz < 0 || gx >= f.nx || gz >= f.nz ) continue;
				const size_t c = (size_t)gz * f.nx + gx;
				if ( !f.in[c] ) continue;
				// (under a pavement the road's own bake made its ground and protected it; any texel it left is taken here)
				const float h = spline_fillheight( f, wx, wz ) - std::max( 4.0f, f.K[c] ) - SPLINE_PAVE_FALL * f.W[c] - 1.0f;
				const uint32_t hIndex = (SPLINE_MAP_SIZE - 1 - iz) * SPLINE_MAP_SIZE + ix;
				sSplineBakeTexel b;
				b.x = (uint16_t)ix;
				b.z = (uint16_t)iz;
				b.heightBefore = pH[ hIndex ];
				b.typeBefore = pT[ hIndex ];
				b.matBefore = pM ? pM[ key ] : 0;
				b.grassBefore = pG ? pG[ key ] : 0;
				pH[ hIndex ] = GGTerrain::GGTerrain_HeightToEdit( h );
				pT[ hIndex ] = 1;
				b.flags = SPLINE_TEXEL_CARRIAGEWAY | SPLINE_TEXEL_HEIGHT;
				if ( pM && f.mat[c] > 0 ) { pM[ key ] = (uint8_t)f.mat[c]; b.flags |= SPLINE_TEXEL_MATERIAL; }
				if ( pG ) { pG[ key ] &= 0x80; b.flags |= SPLINE_TEXEL_GRASS; }
				b.heightAfter = pH[ hIndex ];
				b.typeAfter = pT[ hIndex ];
				b.matAfter = pM ? pM[ key ] : 0;
				b.grassAfter = pG ? pG[ key ] : 0;
				sp.baked.push_back( b );
				protectedTexels.insert( key );
				spline_texelbounds( ix, iz, pBounds );
			}
		}
		std::vector<GGTrees::GGTreeSlot> trees;
		GGTrees::GGTrees_GetTreesInRect( f.bounds[0], f.bounds[1], f.bounds[2], f.bounds[3], trees, true ); // as a road's (spline_bakeroad)
		for ( const GGTrees::GGTreeSlot& tree : trees )
		{
			if ( tree.data & GGTrees::GGTREES_FLAG_KEEPFROMROADS ) continue;
			const int gx = (int)floorf( (tree.trunkX - f.x0) / SPLINE_FILL_STEP + 0.5f ), gz = (int)floorf( (tree.trunkZ - f.z0) / SPLINE_FILL_STEP + 0.5f );
			if ( gx < 0 || gz < 0 || gx >= f.nx || gz >= f.nz || !f.in[ (size_t)gz * f.nx + gx ] ) continue;
			GGTrees::GGTrees_HideTree( tree.id );
			sSplineBakeTree record;
			record.id = tree.id;
			record.x = tree.x;
			record.z = tree.z;
			record.data = tree.data;
			sp.bakedTrees.push_back( record );
			const int ix = (int)(toTexel( tree.trunkX ) + 0.5f), iz = (int)(toTexel( tree.trunkZ ) + 0.5f);
			if ( ix >= 0 && iz >= 0 && ix < SPLINE_MAP_SIZE && iz < SPLINE_MAP_SIZE ) spline_texelbounds( ix, iz, pBounds );
		}
	}
}


// a chunk's body gone (a level change, a chunk built again)
static void spline_deletepavebody( sSplinePaveChunk& chunk )
{
	if ( chunk.body && g.gphysicssessionactive ) ODEDeleteStaticTriangleMeshData( chunk.body );
	chunk.body = 0;
}

// the chunks' bodies made when a game's physics runs (the first frame of its session, and a chunk built during it), and
// forgotten when it ends (ODEEnd deleted them)
static void spline_pavephysics( void )
{
	if ( !g.gphysicssessionactive )
	{
		if ( g_bSplinePaveBodies ) for ( auto& entry : g_SplinePaveChunks ) entry.second.body = 0;
		g_bSplinePaveBodies = false;
		return;
	}
	for ( auto& entry : g_SplinePaveChunks )
	{
		sSplinePaveChunk& chunk = entry.second;
		if ( chunk.body || chunk.triangles.size() < 9 ) continue;
		chunk.body = ODECreateStaticTriangleMeshData( chunk.triangles.data(), (int)(chunk.triangles.size() / 9), SPLINE_PAVE_MATERIAL );
		g_bSplinePaveBodies = true;
	}
}

static void spline_deletepavements( void )
{
	for ( auto& chunk : g_SplinePaveChunks )
	{
		WickedCall_DeleteCodeMesh( chunk.second.object );
		spline_deletepavebody( chunk.second );
	}
	for ( const auto& material : g_SplinePaveMaterials ) WickedCall_DeleteCodeMaterial( material.second );
	g_SplinePaveChunks.clear();
	g_SplinePaveMaterials.clear();
	g_SplinePaveBuilt.clear();
	g_SplinePaveApplied = g_SplinePavePending = 0;
	g_iSplinePaveStill = 0;
}

// builds the pavements again where a road changed (its line, width, pavements or bake, or a road's near it), a quarter
// second after the last change, once the terrain is ready; called every frame in the editor and in game
void spline_updatepavements( void )
{
	spline_pavephysics();
	if ( !GGTerrain::GGTerrain_IsReady() || g_iSplineWaterWait > 0 ) return;
	uint64_t total = 0xcbf29ce484222325ULL;
	float reach = 0;
	bool bAnyPave = false;
	for ( const sSpline& s : g_Splines )
	{
		if ( s.kind == SPLINE_KIND_FILL && !s.nodes.empty() )
		{
			const float p[2] = { s.nodes[0].x, s.nodes[0].z };
			total = spline_hashmix( total, &s.id, sizeof(s.id) );
			total = spline_hashmix( total, p, sizeof(p) );
			total = spline_fillsignature( s.road, total );
			continue;
		}
		if ( s.kind != SPLINE_KIND_ROAD ) continue;
		const uint64_t sig = spline_pavesignature( s );
		total = spline_hashmix( total, &s.id, sizeof(s.id) );
		total = spline_hashmix( total, &sig, sizeof(sig) );
		if ( spline_pavesides( s ) )
		{
			bAnyPave = true;
			reach = std::max( reach, s.road.paveWidth + std::max( 0.0f, s.road.paveRadius ) + std::max( 0.0f, -s.road.paveInset ) );
		}
	}
	total = spline_hashmix( total, &g_iSplineFillGrid, sizeof(g_iSplineFillGrid) );
	if ( total == g_SplinePaveApplied ) return;
	if ( !bAnyPave )
	{
		if ( !g_SplinePaveChunks.empty() || !g_SplinePaveBuilt.empty() ) spline_deletepavements();
		g_SplinePaveApplied = total;
		return;
	}
	if ( total != g_SplinePavePending )
	{
		g_SplinePavePending = total;
		g_iSplinePaveStill = 0;
		if ( g_SplinePaveApplied != 0 ) return;
	}
	if ( g_SplinePaveApplied != 0 && ++g_iSplinePaveStill < 15 ) return;
	reach += SPLINE_PAVE_STEP * 2.0f;

	// the rectangles that changed: each changed road's before and now (a road without pavements cuts those near it)
	const bool bAll = g_SplinePaveBuilt.empty();
	std::vector<float> dirty;
	auto addDirty = [&dirty]( const float* b ) { if ( b[0] <= b[2] ) dirty.insert( dirty.end(), b, b + 4 ); };
	std::unordered_set<int> live;
	for ( const sSpline& s : g_Splines )
	{
		if ( s.kind != SPLINE_KIND_ROAD ) continue;
		live.insert( s.id );
		const uint64_t sig = spline_pavesignature( s );
		sSplinePaveBuilt now;
		now.signature = sig;
		spline_bounds( s, s.road.width * 0.5f + reach, now.bounds );
		auto it = g_SplinePaveBuilt.find( s.id );
		if ( it == g_SplinePaveBuilt.end() ) { if ( !bAll || spline_pavesides( s ) ) addDirty( now.bounds ); g_SplinePaveBuilt[ s.id ] = now; }
		else if ( it->second.signature != sig ) { addDirty( it->second.bounds ); addDirty( now.bounds ); it->second = now; }
	}
	for ( auto it = g_SplinePaveBuilt.begin(); it != g_SplinePaveBuilt.end(); )
	{
		if ( live.count( it->first ) ) { ++it; continue; }
		addDirty( it->second.bounds );
		it = g_SplinePaveBuilt.erase( it );
	}
	// the fills: their areas before and now where they were made again (a road round one, or its point, moved)
	// (the bake makes them again before this sees them: the fills last paved are kept here)
	static uint64_t s_fillsPaved = 0;
	static std::vector<float> s_fillsPavedBounds;
	spline_fillregions( false );
	if ( g_SplineFillsFor != s_fillsPaved || bAll )
	{
		for ( size_t k = 0; k + 3 < s_fillsPavedBounds.size(); k += 4 ) addDirty( &s_fillsPavedBounds[k] );
		s_fillsPavedBounds.clear();
		for ( const sSplineFill& f : g_SplineFills )
		{
			if ( f.cells == 0 ) continue;
			addDirty( f.bounds );
			s_fillsPavedBounds.insert( s_fillsPavedBounds.end(), f.bounds, f.bounds + 4 );
		}
		s_fillsPaved = g_SplineFillsFor;
	}
	float fillReach = reach;
	for ( const sSplineFill& f : g_SplineFills ) if ( f.cells > 0 ) fillReach = std::max( fillReach, f.maxDist + f.maxW + SPLINE_FILL_STEP * 4.0f );

	// the chunks under them
	const float size = SPLINE_PAVE_STEP * SPLINE_PAVE_CELLS;
	std::unordered_set<int64_t> chunks;
	std::vector<std::pair<int, int>> chunkList;
	for ( size_t k = 0; k + 3 < dirty.size(); k += 4 )
	{
		const int x0 = (int)floorf( dirty[k] / size ), z0 = (int)floorf( dirty[k+1] / size );
		const int x1 = (int)floorf( dirty[k+2] / size ), z1 = (int)floorf( dirty[k+3] / size );
		for ( int cz = z0; cz <= z1; cz++ ) for ( int cx = x0; cx <= x1; cx++ ) if ( chunks.insert( spline_pavechunkkey( cx, cz ) ).second ) chunkList.push_back( { cx, cz } );
	}

	// the roads near them, with their materials
	float area[4] = { FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX };
	for ( const auto& chunk : chunkList )
	{
		area[0] = std::min( area[0], chunk.first * size ); area[1] = std::min( area[1], chunk.second * size );
		area[2] = std::max( area[2], (chunk.first + 1) * size ); area[3] = std::max( area[3], (chunk.second + 1) * size );
	}
	std::vector<sSplinePaveRoad> roads;
	std::vector<uint64_t> materials;
	std::unordered_map<std::string, int> materialIndex;
	// a set of textures' place in the list, made once (the normal and surface beside the colour by name where none is
	// kept: a road set before they were found)
	auto materialFor = [&materials, &materialIndex]( const char* pColour, const char* pNormal, const char* pSurface )
	{
		const std::string key = std::string( pColour ) + "|" + pNormal + "|" + pSurface;
		auto it = materialIndex.find( key );
		if ( it == materialIndex.end() )
		{
			auto made = g_SplinePaveMaterials.find( key );
			uint64_t material = made != g_SplinePaveMaterials.end() ? made->second : 0;
			if ( !material )
			{
				sSplineRoad textures;
				strcpy_s( textures.paveColour, 260, pColour );
				strcpy_s( textures.paveNormal, 260, pNormal );
				strcpy_s( textures.paveSurface, 260, pSurface );
				spline_pavebeside( textures );
				material = WickedCall_CreateCodeMaterial( textures.paveColour, textures.paveNormal, textures.paveSurface );
				g_SplinePaveMaterials[ key ] = material;
			}
			it = materialIndex.emplace( key, (int)materials.size() ).first;
			materials.push_back( material );
		}
		return it->second;
	};
	for ( int si = 0; si < (int)g_Splines.size() && !chunkList.empty(); si++ )
	{
		const sSpline& s = g_Splines[ si ];
		if ( s.kind != SPLINE_KIND_ROAD || s.nodes.size() < 2 || s.road.width <= 0 ) continue;
		float b[4];
		spline_bounds( s, s.road.width * 0.5f + fillReach, b );
		if ( b[0] > area[2] || b[2] < area[0] || b[1] > area[3] || b[3] < area[1] ) continue;
		sSplinePaveRoad pr;
		spline_paveroad( si, pr );
		if ( pr.x.size() < 2 ) continue;
		if ( pr.sides ) pr.material = materialFor( s.road.paveColour, s.road.paveNormal, s.road.paveSurface );
		roads.push_back( std::move( pr ) );
	}
	// each fill's grid by its spline's settings, and its own paving
	for ( sSplineFill& f : g_SplineFills )
	{
		f.material = -1;
		f.mode = SPLINE_FILLMODE_ROADS;
		f.ax = f.longAx; f.az = f.longAz; f.ox = f.longOx; f.oz = f.longOz;
		if ( f.si < 0 || f.si >= (int)g_Splines.size() || f.cells == 0 ) continue;
		const sSplineRoad& r = g_Splines[ f.si ].road;
		if ( r.fillGrid == SPLINE_FILLGRID_WORLD ) { f.ax = 1; f.az = 0; f.ox = 0; f.oz = 0; }
		else if ( r.fillGrid == SPLINE_FILLGRID_ANGLE )
		{
			f.ax = cosf( r.fillAngle * 0.01745329f );
			f.az = sinf( r.fillAngle * 0.01745329f );
		}
		if ( spline_fillownpaving( r ) )
		{
			f.material = materialFor( r.fillColour, r.fillNormal, r.fillSurface );
			f.mode = r.fillMode;
			f.tile = std::max( 1.0f, r.fillTileSize );
		}
	}
	std::vector<char> meets;
	spline_pavemeets( roads, meets );
	std::vector<sSplinePaveCorner> corners;
	spline_pavejoins( roads, meets, corners );
	if ( g_pSplinePaveDump )
	{
		for ( const sSplinePaveRoad& pr : roads )
		{
			if ( pr.sides ) fprintf( g_pSplinePaveDump, "R %d %d %d %.2f %.2f %.2f %s\n", pr.si, pr.material, pr.sides, pr.width, pr.tile, pr.halfWidth, g_Splines[ pr.si ].name );
		}
	}
	for ( const auto& chunk : chunkList )
	{
		const int64_t key = spline_pavechunkkey( chunk.first, chunk.second );
		g_SplinePaveLift.insert( key );
		auto it = g_SplinePaveChunks.find( key );
		if ( it != g_SplinePaveChunks.end() )
		{
			WickedCall_DeleteCodeMesh( it->second.object );
			spline_deletepavebody( it->second );
			g_SplinePaveChunks.erase( it );
		}
		sSplinePaveChunk built;
		built.object = spline_buildpavechunk( chunk.first, chunk.second, roads, meets, corners, materials, reach, built.triangles );
		if ( built.object ) g_SplinePaveChunks[ key ] = std::move( built );
	}
	if ( g_pSplinePaveDump )
	{
		// and the roads' edge lines ("E si side ax az bx bz halfwidth dash", then the kerb's outline distance at its start, middle
		// and end and the distance it should be: in from the carriageway's edge by the edge inset, the kerb in by Kerb Offset
		// on a side with a pavement; -1 its left, 1 its right)
		std::vector<int> nearRoads, nearIndex;
		std::vector<std::vector<int>> nearSegs;
		std::vector<const sSplinePaveCorner*> nearCorners;
		std::vector<sSplinePaveNear> nears;
		auto outlineAt = [&]( float px, float pz ) -> float
		{
			const float rect[4] = { px - 1.0f, pz - 1.0f, px + 1.0f, pz + 1.0f };
			float maxWidth = 0;
			spline_paveroadsnear( roads, corners, rect, reach, nearRoads, nearIndex, nearSegs, nearCorners, &maxWidth );
			if ( nearRoads.empty() ) return FLT_MAX;
			int arg = -1;
			return spline_paveoutlineat( roads, nearRoads, nearSegs, meets, nearCorners.data(), nearCorners.size(), reach, px, pz, nears, &arg );
		};
		for ( int si = 0; si < (int)g_Splines.size(); si++ )
		{
			const sSplineRoad& r = g_Splines[ si ].road;
			if ( g_Splines[ si ].kind != SPLINE_KIND_ROAD || !r.markEdges ) continue;
			sSplineMarkings lines;
			spline_markings( si, lines );
			const int paveSides = spline_pavesides( g_Splines[ si ] );
			for ( size_t k = 0; k < lines.pieces.size() && k < lines.side.size(); k++ )
			{
				if ( !lines.side[k] ) continue;
				const GGTerrain::GGTerrainMarking& p = lines.pieces[k];
				const bool bKerb = (paveSides & (lines.side[k] < 0 ? SPLINE_PAVE_LEFT : SPLINE_PAVE_RIGHT)) != 0;
				const float want = -(r.markEdgeInset - (bKerb ? r.paveInset : 0.0f));
				fprintf( g_pSplinePaveDump, "E %d %d %.2f %.2f %.2f %.2f %.2f %.1f %.2f %.2f %.2f %.2f\n", si, (int)lines.side[k], p.ax, p.az, p.bx, p.bz, p.halfWidth, p.dash,
					outlineAt( p.ax, p.az ), outlineAt( (p.ax + p.bx) * 0.5f, (p.az + p.bz) * 0.5f ), outlineAt( p.bx, p.bz ), want );
			}
		}
		fprintf( g_pSplinePaveDump, "DONE %d\n", (int)chunkList.size() );
		fclose( g_pSplinePaveDump );
		g_pSplinePaveDump = nullptr;
	}
	g_SplinePaveApplied = total;
	// bodies for the chunks built now, while a game's physics runs
	spline_pavephysics();
}

// places the spline's layers along it, taking away what they placed before (a frozen layer's stay). None goes on another
// road's carriageway (a junction, a crossing), a road's in water (a river crossing it), nor within Keep Apart of one an
// earlier spline in the list placed of the same entity (no clumps where roads meet)
static void spline_place( int si )
{
	sSpline& s = g_Splines[ si ];
	spline_unplace( s );
	if ( s.kind != SPLINE_KIND_ROAD && s.kind != SPLINE_KIND_RIVER ) return;
	std::vector<sSplineAvoid> avoid;
	{
		float bounds[4];
		spline_bounds( s, 3000.0f, bounds );
		for ( int sj = 0; sj < (int)g_Splines.size(); sj++ )
		{
			const sSpline& o = g_Splines[ sj ];
			if ( sj == si || o.kind != SPLINE_KIND_ROAD || o.baked.empty() ) continue;
			sSplineAvoid road;
			spline_bounds( o, o.road.width * 0.5f + 100.0f, road.bounds );
			if ( !spline_overlap( bounds, road.bounds ) ) continue;
			spline_sample( o, 100.0f, road.line );
			road.halfWidth = o.road.width * 0.5f + 60.0f;
			avoid.push_back( road );
		}
	}
	auto onAnotherRoad = [&avoid]( float x, float z ) { return spline_oncarriageway( avoid, x, z ); };
	// and off its own, where a layer beside it reaches across the inside of a sharp bend
	auto onOwnRoad = [&]( float x, float z, const std::vector<sRoadSample>& line, float halfWidth )
	{
		const float within = std::max( 0.0f, halfWidth - 10.0f );
		for ( size_t j = 1; j < line.size(); j++ )
		{
			const float dx = line[ j ].x - line[ j - 1 ].x, dz = line[ j ].z - line[ j - 1 ].z;
			const float len2 = dx * dx + dz * dz;
			const float t = len2 > 0 ? std::min( 1.0f, std::max( 0.0f, ((x - line[ j - 1 ].x) * dx + (z - line[ j - 1 ].z) * dz) / len2 ) ) : 0.0f;
			const float qx = line[ j - 1 ].x + dx * t - x, qz = line[ j - 1 ].z + dz * t - z;
			if ( qx * qx + qz * qz < within * within ) return true;
		}
		return false;
	};
	std::vector<sRoadSample> c;
	std::vector<int> nodeSample;
	if ( !spline_centreline( s, 50.0f, c, nodeSample ) ) return;
	const int n = (int)c.size();
	const float length = c[ n - 1 ].s;
	const float edge = s.kind == SPLINE_KIND_ROAD ? spline_carriage( s.road ) * 0.5f : s.river.bedWidth * 0.5f;
	for ( int li = 0; li < (int)s.layers.size(); li++ )
	{
		const sSplineLayer& layer = s.layers[ li ];
		if ( !layer.enabled || layer.frozen || layer.entity[0] == 0 || layer.spacing < 10.0f ) continue;
		int k = 0, count = 0, number = 0;
		std::string baseName;
		for ( float along = layer.start; along <= length && count < 4000; along += layer.spacing, count++ )
		{
			int sides[2] = { 0, 0 }, sideCount = 0;
			switch ( layer.side )
			{
				case SPLINE_SIDE_LEFT: sides[ sideCount++ ] = -1; break;
				case SPLINE_SIDE_RIGHT: sides[ sideCount++ ] = 1; break;
				case SPLINE_SIDE_ALTERNATE: sides[ sideCount++ ] = (count & 1) ? 1 : -1; break;
				case SPLINE_SIDE_CENTRE: sides[ sideCount++ ] = 0; break;
				default: sides[ sideCount++ ] = -1; sides[ sideCount++ ] = 1; break;
			}
			for ( int iSide = 0; iSide < sideCount; iSide++ )
			{
				// a slot whose entity was detached stays empty
				const int slot = count * 2 + iSide;
				bool bSkipped = false;
				for ( const sSplineSkip& skip : s.skipped ) if ( skip.layer == li && skip.slot == slot ) { bSkipped = true; break; }
				if ( bSkipped ) continue;
				const int side = sides[ iSide ];
				const uint32_t salt = (uint32_t)(side + 1);
				float d = along + (spline_random( s.id, li, count, salt * 3 + 0 ) * 2.0f - 1.0f) * layer.jitter;
				d = std::min( length, std::max( 0.0f, d ) );
				while ( k > 0 && c[ k ].s > d ) k--;
				while ( k < n - 2 && c[ k + 1 ].s < d ) k++;
				const float span = c[ k + 1 ].s - c[ k ].s;
				const float tt = span > 0 ? (d - c[ k ].s) / span : 0.0f;
				float tx = c[ k + 1 ].x - c[ k ].x, tz = c[ k + 1 ].z - c[ k ].z;
				const float len = sqrtf( tx * tx + tz * tz );
				if ( len > 0 ) { tx /= len; tz /= len; }
				const float nx = -tz, nz = tx; // right of the way downstream
				float lateral = side == 0 ? layer.offset : side * (edge + layer.offset);
				lateral += (spline_random( s.id, li, count, salt * 3 + 1 ) * 2.0f - 1.0f) * layer.jitterAcross;
				const float px = c[ k ].x + (c[ k + 1 ].x - c[ k ].x) * tt + nx * lateral;
				const float pz = c[ k ].z + (c[ k + 1 ].z - c[ k ].z) * tt + nz * lateral;
				if ( s.kind == SPLINE_KIND_RIVER && layer.minTurbulence > 0.0f && spline_riverturbulenceat( px, pz ) < layer.minTurbulence ) continue;
				if ( onAnotherRoad( px, pz ) ) continue;
				if ( s.kind == SPLINE_KIND_ROAD && fabsf( lateral ) >= edge && onOwnRoad( px, pz, c, edge ) ) continue;
				float py = 0;
				if ( !GGTerrain::GGTerrain_GetHeight( px, pz, &py, 1, 1 ) || py != py ) py = spline_groundy( px, pz );
				if ( s.kind == SPLINE_KIND_ROAD )
				{
					int isRiver = 0;
					if ( spline_waterheightat( px, pz, &isRiver ) > py + 5.0f ) continue; // in water
				}
				if ( layer.keepApart > 0.0f )
				{
					bool bTooNear = false;
					const float apart2 = layer.keepApart * layer.keepApart;
					for ( int sj = 0; sj < si && !bTooNear; sj++ )
					{
						const sSpline& o = g_Splines[ sj ];
						for ( const sSplinePlaced& other : o.placed )
						{
							if ( other.layer < 0 || other.layer >= (int)o.layers.size() || _stricmp( o.layers[ other.layer ].entity, layer.entity ) != 0 ) continue;
							if ( (other.x - px) * (other.x - px) + (other.z - pz) * (other.z - pz) < apart2 ) { bTooNear = true; break; }
						}
					}
					if ( bTooNear ) continue;
				}
				py += layer.height;
				const float heading = GGToDegree( atan2f( tx, tz ) );
				float yaw = heading;
				if ( layer.facing == SPLINE_FACE_MIRRORED && side < 0 ) yaw = heading + 180.0f;
				if ( layer.facing == SPLINE_FACE_RANDOM ) yaw = spline_random( s.id, li, count, salt * 3 + 2 ) * 360.0f;
				yaw += layer.turn;
				while ( yaw >= 360.0f ) yaw -= 360.0f;
				while ( yaw < 0.0f ) yaw += 360.0f;
				const float scale = layer.scaleMin + (layer.scaleMax - layer.scaleMin) * spline_random( s.id, li, count, salt * 3 + 3 );
				float normal[3] = { 0, 1, 0 };
				if ( layer.followSlope )
				{
					// the ground's slope across 60 u
					const float step = 30.0f;
					float hx[2], hz[2];
					for ( int j = 0; j < 2; j++ )
					{
						const float dd = j ? step : -step;
						if ( !GGTerrain::GGTerrain_GetHeight( px + dd, pz, &hx[j], 1, 1 ) || hx[j] != hx[j] ) hx[j] = spline_groundy( px + dd, pz );
						if ( !GGTerrain::GGTerrain_GetHeight( px, pz + dd, &hz[j], 1, 1 ) || hz[j] != hz[j] ) hz[j] = spline_groundy( px, pz + dd );
					}
					normal[0] = -(hx[1] - hx[0]) / (2.0f * step);
					normal[2] = -(hz[1] - hz[0]) / (2.0f * step);
				}
				const int e = spline_addelement( layer.entity, px, py, pz, yaw, scale, layer.followSlope ? normal : nullptr, layer.layFlat );
				if ( e <= 0 ) break;
				t.entityelement[ e ].eleprof.iObjectReserved1 = SPLINE_ENTITY_TAG;
				t.entityelement[ e ].eleprof.iObjectReserved2 = s.id;
				t.entityelement[ e ].eleprof.iObjectReserved3 = li;
				// named as the entity (the game's systems find entities by name) or as the layer says, with __NN after it, on
				// from the highest of that name already in the level
				if ( baseName.empty() )
				{
					baseName = layer.name[0] ? layer.name : t.entityelement[ e ].eleprof.name_s.Get();
					number = spline_lastnamenumber( baseName, e );
				}
				if ( !baseName.empty() )
				{
					char suffix[ 16 ];
					sprintf_s( suffix, 16, "__%02d", ++number );
					t.entityelement[ e ].eleprof.name_s = (baseName + suffix).c_str();
				}
				sSplinePlaced placed;
				placed.layer = li;
				placed.x = t.entityelement[ e ].x;
				placed.y = t.entityelement[ e ].y;
				placed.z = t.entityelement[ e ].z;
				placed.slot = slot;
				s.placed.push_back( placed );
				if ( g_bSplineLockPlaced ) spline_lockentity( e, true );
			}
		}
	}
	g.projectmodified = 1;
}

// places the layers of the splines whose layers or bake changed, once nothing is being dragged or edited, a river's once
// its water is built (its rapids)
// every spline's entities locked or unlocked (Lock Placed Entities; the editor doesn't save its locks, so again after a load),
// and an entity tagged for a spline the level no longer has made ordinary (left by one deleted or merged away before
// 2026-11-03, and none a new spline given its id may take)
static void spline_sweepowned( void )
{
	std::unordered_set<int> ids;
	for ( const sSpline& s : g_Splines ) ids.insert( s.id );
	for ( int e = 1; e <= g.entityelementlist; e++ )
	{
		if ( t.entityelement[ e ].maintype == 0 || t.entityelement[ e ].bankindex <= 0 ) continue;
		if ( t.entityelement[ e ].eleprof.iObjectReserved1 != SPLINE_ENTITY_TAG ) continue;
		if ( ids.find( t.entityelement[ e ].eleprof.iObjectReserved2 ) == ids.end() )
		{
			if ( g_bSplineLoadedOK ) spline_detachentitytag( e );
			continue;
		}
		if ( (t.entityelement[ e ].editorlock != 0) != g_bSplineLockPlaced ) spline_lockentity( e, g_bSplineLockPlaced );
	}
}

// the spline (road or river) one of whose layers placed this entity and owns it, its name in pName; false for any other
bool spline_entityowner( int e, char* pName, int nameSize )
{
	if ( e <= 0 || e > g.entityelementlist || t.entityelement[ e ].eleprof.iObjectReserved1 != SPLINE_ENTITY_TAG ) return false;
	for ( const sSpline& s : g_Splines )
	{
		if ( !spline_owns( s, e ) ) continue;
		if ( pName && nameSize > 0 ) strcpy_s( pName, nameSize, s.name );
		return true;
	}
	return false;
}

// one of a spline's entities made an ordinary one where it stands: the spline no longer moves or removes it, and places
// none in its place again (Fill Detached Places on its layer does)
void spline_detachentity( int e )
{
	if ( e <= 0 || e > g.entityelementlist ) return;
	for ( sSpline& s : g_Splines )
	{
		if ( !spline_owns( s, e ) ) continue;
		const sSplinePlaced* pRecord = spline_placedrecord( s, e );
		if ( pRecord )
		{
			if ( pRecord->slot >= 0 )
			{
				sSplineSkip skip;
				skip.layer = pRecord->layer;
				skip.slot = pRecord->slot;
				s.skipped.push_back( skip );
			}
			s.placed.erase( s.placed.begin() + (pRecord - s.placed.data()) );
		}
		spline_detachentitytag( e );
		return;
	}
}

static int spline_liftplaced( const std::unordered_set<int64_t>* pChunks, int splineID );

static void spline_placechanged( void )
{
	if ( iDragNode >= 0 || ImGui::IsAnyItemActive() ) return;
	if ( ImGui::GetFrameCount() - g_iSplineLoadFrame < SPLINE_LOAD_SETTLE_FRAMES ) return;
	static int s_iSweptLoadFrame = -1000000;
	if ( s_iSweptLoadFrame != g_iSplineLoadFrame )
	{
		s_iSweptLoadFrame = g_iSplineLoadFrame;
		spline_sweepowned();
	}
	// in list order, so a spline placing again is seen by the later ones near it in the same pass; entities carrying lights
	// (lamps) rebuild the light list once, after the pass
	bool bHeld = false;
	for ( int si = 0; si < (int)g_Splines.size(); si++ )
	{
		sSpline& s = g_Splines[ si ];
		const uint64_t signature = spline_layersignature( si );
		if ( signature == s.placedSignature ) continue;
		if ( s.kind == SPLINE_KIND_RIVER && !s.baked.empty() && s.waterShape != spline_watershape( s ) ) continue;
		if ( !bHeld ) { lighting_holdrefresh( true ); bHeld = true; }
		spline_place( si );
		spline_liftplaced( nullptr, s.id );
		s.placedSignature = spline_layersignature( si );
	}
	if ( bHeld ) lighting_holdrefresh( false );
}

// a road layer's entities stand on the floor under them (the terrain, or a pavement or fill on it: spline_floorheight)
// at their layer's height: those in the pavement chunks given (built again since), or one spline's (its id), or all; a
// layer places on the terrain, and the pavements are built a moment after the road's bake
// the lifts so far: calls, the entities looked at and moved, their time (SET_FLOORACCURATE)
static uint32_t g_uSplineLiftCalls = 0, g_uSplineLiftLooked = 0, g_uSplineLiftMoved = 0;
static double g_dSplineLiftMs = 0, g_dSplineLiftMaxMs = 0;
static int spline_liftplaced( const std::unordered_set<int64_t>* pChunks, int splineID )
{
	LARGE_INTEGER qf, q0;
	QueryPerformanceFrequency( &qf );
	QueryPerformanceCounter( &q0 );
	struct sLiftTimer
	{
		LARGE_INTEGER& qf; LARGE_INTEGER& q0;
		~sLiftTimer()
		{
			LARGE_INTEGER q1;
			QueryPerformanceCounter( &q1 );
			const double ms = (double)( q1.QuadPart - q0.QuadPart ) * 1000.0 / (double)qf.QuadPart;
			g_dSplineLiftMs += ms;
			if ( ms > g_dSplineLiftMaxMs ) g_dSplineLiftMaxMs = ms;
			g_uSplineLiftCalls++;
		}
	} timer{ qf, q0 };
	const float size = SPLINE_PAVE_STEP * SPLINE_PAVE_CELLS;
	int moved = 0;
	for ( int e = 1; e <= g.entityelementlist && e < (int)t.entityelement.size(); e++ )
	{
		entitytype& ee = t.entityelement[ e ];
		if ( ee.bankindex <= 0 || ee.eleprof.iObjectReserved1 != SPLINE_ENTITY_TAG ) continue;
		if ( splineID >= 0 && ee.eleprof.iObjectReserved2 != splineID ) continue;
		if ( pChunks && !pChunks->count( spline_pavechunkkey( (int)floorf( ee.x / size ), (int)floorf( ee.z / size ) ) ) ) continue;
		sSpline* pS = nullptr;
		for ( sSpline& s : g_Splines ) if ( s.id == ee.eleprof.iObjectReserved2 ) { pS = &s; break; }
		const int li = ee.eleprof.iObjectReserved3;
		if ( !pS || pS->kind != SPLINE_KIND_ROAD || li < 0 || li >= (int)pS->layers.size() || pS->layers[ li ].frozen ) continue;
		g_uSplineLiftLooked++;
		const float y = spline_floorheight( ee.x, ee.z ) + pS->layers[ li ].height;
		if ( fabsf( ee.y - y ) < 0.05f ) continue;
		g_uSplineLiftMoved++;
		for ( sSplinePlaced& p : pS->placed )
		{
			if ( p.layer == li && fabsf( p.x - ee.x ) < 0.5f && fabsf( p.z - ee.z ) < 0.5f && fabsf( p.y - ee.y ) < 0.5f ) { p.y = y; break; }
		}
		ee.y = y;
		if ( ee.obj > 0 && ObjectExist( ee.obj ) == 1 ) PositionObject( ee.obj, ee.x, ee.y, ee.z );
		moved++;
	}
	if ( moved )
	{
		extern void lighting_refreshorhold( void );
		lighting_refreshorhold();
		spline_modified();
	}
	return moved;
}

// the editor, after the pavements are built again: the road layers' entities in those chunks set on them
void spline_editorliftplaced( void )
{
	if ( g_SplinePaveLift.empty() ) return;
	spline_liftplaced( &g_SplinePaveLift, -1 );
	g_SplinePaveLift.clear();
}

// a new layer, empty until an entity is chosen, its placing set for the spline's kind: along a road both sides 30.8 m
// apart (the defaults), along a river spread like rocks
static sSplineLayer spline_newlayer( const sSpline& s )
{
	sSplineLayer layer;
	if ( s.kind != SPLINE_KIND_ROAD )
	{
		layer.spacing = 600.0f;
		layer.offset = 150.0f;
		layer.side = SPLINE_SIDE_BOTH;
		layer.facing = SPLINE_FACE_RANDOM;
		layer.scaleMin = 70.0f;
		layer.scaleMax = 140.0f;
		layer.jitter = 150.0f;
		layer.jitterAcross = 150.0f;
		layer.keepApart = 0.0f;
	}
	return layer;
}

//
// The 3D view
//

static bool spline_project( float x, float y, float z, ImVec2* pOut )
{
	ImVec2 other;
	if ( !Convert3DLineTo2D( x, y, z, x, y, z, pOut, &other ) ) return false;
	*pOut += ImGui::GetMainViewport()->Pos;
	return true;
}

static bool spline_projectline( float x1, float y1, float z1, float x2, float y2, float z2, ImVec2* pA, ImVec2* pB )
{
	if ( !Convert3DLineTo2D( x1, y1, z1, x2, y2, z2, pA, pB ) ) return false;
	*pA += ImGui::GetMainViewport()->Pos;
	*pB += ImGui::GetMainViewport()->Pos;
	return true;
}

static float spline_distance2d( ImVec2 a, ImVec2 b )
{
	return sqrtf( (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) );
}

// the distance from p to the screen segment a-b, and how far along it the nearest point is
static float spline_distancetosegment( ImVec2 p, ImVec2 a, ImVec2 b, float* pAlong )
{
	const float dx = b.x - a.x, dy = b.y - a.y;
	const float len2 = dx * dx + dy * dy;
	float t = len2 > 0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2 : 0;
	if ( t < 0 ) t = 0;
	if ( t > 1 ) t = 1;
	*pAlong = t;
	return spline_distance2d( p, ImVec2( a.x + dx * t, a.y + dy * t ) );
}

// the nearest node on screen within radius, preferring the selected spline; skip leaves out one spline's nodes
static bool spline_picknode( ImVec2 mouse, float radius, int skipSpline, int skipNode, int* pSpline, int* pNode )
{
	float best = radius;
	bool bFound = false;
	for ( int si = 0; si < (int)g_Splines.size(); si++ )
	{
		const sSpline& s = g_Splines[ si ];
		for ( int ni = 0; ni < (int)s.nodes.size(); ni++ )
		{
			if ( si == skipSpline && ni == skipNode ) continue;
			ImVec2 p;
			if ( !spline_project( s.nodes[ni].x, spline_groundy( s.nodes[ni].x, s.nodes[ni].z ) + SPLINE_DRAW_LIFT, s.nodes[ni].z, &p ) ) continue;
			float d = spline_distance2d( mouse, p );
			if ( si == g_iSplineSelected ) d -= 1.0f;
			if ( d < best ) { best = d; *pSpline = si; *pNode = ni; bFound = true; }
		}
	}
	return bFound;
}

// the nearest handle of the selected Bezier spline within radius: 1 in, 2 out
// a node's handle (1 in, 2 out) is shown and can be dragged where its segment is Bezier
static bool spline_handleshown( const sSpline& s, int ni, int h )
{
	const int n = (int)s.nodes.size();
	if ( h == 1 ) return (ni > 0 || (s.closed && n > 2)) && spline_segcurve( s, spline_wrap( s, ni - 1 ) ) == SPLINE_CURVE_BEZIER;
	return ni < spline_segments( s ) && spline_segcurve( s, ni ) == SPLINE_CURVE_BEZIER;
}

static bool spline_pickhandle( ImVec2 mouse, float radius, int* pNode, int* pHandle )
{
	if ( g_iSplineSelected < 0 ) return false;
	const sSpline& s = g_Splines[ g_iSplineSelected ];
	float best = radius;
	bool bFound = false;
	for ( int ni = 0; ni < (int)s.nodes.size(); ni++ )
	{
		for ( int h = 1; h <= 2; h++ )
		{
			if ( !spline_handleshown( s, ni, h ) ) continue;
			const float hx = s.nodes[ni].x + (h == 1 ? s.nodes[ni].inX : s.nodes[ni].outX);
			const float hz = s.nodes[ni].z + (h == 1 ? s.nodes[ni].inZ : s.nodes[ni].outZ);
			ImVec2 p;
			if ( !spline_project( hx, spline_groundy( hx, hz ) + SPLINE_DRAW_LIFT, hz, &p ) ) continue;
			const float d = spline_distance2d( mouse, p );
			if ( d < best ) { best = d; *pNode = ni; *pHandle = h; bFound = true; }
		}
	}
	return bFound;
}

// the nearest point on a spline's curve on screen within radius (one spline, or every spline but skip when only < 0)
static bool spline_pickcurve( ImVec2 mouse, float radius, int only, int skip, int* pSpline, int* pSeg, float* pT )
{
	float best = radius;
	bool bFound = false;
	std::vector<sSplinePoint> points;
	for ( int si = 0; si < (int)g_Splines.size(); si++ )
	{
		if ( (only >= 0 && si != only) || si == skip ) continue;
		spline_sample( g_Splines[ si ], 100.0f, points );
		for ( size_t k = 1; k < points.size(); k++ )
		{
			const sSplinePoint& p0 = points[ k - 1 ];
			const sSplinePoint& p1 = points[ k ];
			ImVec2 a, b;
			if ( !spline_projectline( p0.x, p0.y + SPLINE_DRAW_LIFT, p0.z, p1.x, p1.y + SPLINE_DRAW_LIFT, p1.z, &a, &b ) ) continue;
			float along;
			const float d = spline_distancetosegment( mouse, a, b, &along );
			if ( d < best )
			{
				best = d;
				*pSpline = si;
				*pSeg = p0.seg;
				const float t1 = (p1.seg == p0.seg) ? p1.t : 1.0f;
				*pT = p0.t + (t1 - p0.t) * along;
				bFound = true;
			}
		}
	}
	return bFound;
}

static bool spline_terrainpick( float* pX, float* pY, float* pZ )
{
	return WickedCall_GetPick( pX, pY, pZ, NULL, NULL, NULL, NULL, GGRENDERLAYERS_TERRAIN );
}

static void spline_draw( void )
{
	ImGuiViewport* pViewport = ImGui::GetMainViewport();
	if ( !pViewport ) return;
	ImDrawList* dl = ImGui::GetForegroundDrawList( pViewport );
	if ( !dl ) return;
	// clipped to the 3D view: its window's own rectangle in ImGui's coordinates. renderTargetAreaPos is converted for the
	// renderer (moved by the main viewport's place on the desktop and the menu bar), so as a clip it let the curves run up
	// over the tab and the toolbar above the view
	ImVec2 clipMin = renderTargetAreaPos, clipMax = renderTargetAreaPos + renderTargetAreaSize;
	if ( ImGuiWindow* pView = ImGui::FindWindowByName( TABEDITORNAME ) )
	{
		clipMin = pView->InnerRect.Min;
		clipMax = pView->InnerRect.Max;
	}
	dl->PushClipRect( clipMin, clipMax );
	dl->AddCallback( (ImDrawCallback)10, NULL ); // force render

	std::vector<sSplinePoint> points;
	for ( int si = 0; si < (int)g_Splines.size(); si++ )
	{
		const sSpline& s = g_Splines[ si ];
		const bool bSelected = (si == g_iSplineSelected);
		const ImU32 lineCol = bSelected ? IM_COL32( 255, 205, 40, 255 ) : IM_COL32( 255, 205, 40, 120 );
		spline_sample( s, bSelected ? 150.0f : 300.0f, points );
		for ( size_t k = 1; k < points.size(); k++ )
		{
			ImVec2 a, b;
			if ( !spline_projectline( points[k-1].x, points[k-1].y + SPLINE_DRAW_LIFT, points[k-1].z, points[k].x, points[k].y + SPLINE_DRAW_LIFT, points[k].z, &a, &b ) ) continue;
			if ( bSelected && points[k-1].seg == g_iSplineSegSelected ) dl->AddLine( a, b, IM_COL32( 255, 255, 255, 255 ), 5.0f );
			else dl->AddLine( a, b, lineCol, bSelected ? 3.0f : 2.0f );
		}
		for ( int ni = 0; ni < (int)s.nodes.size(); ni++ )
		{
			const sSplineNode& node = s.nodes[ ni ];
			const float ny = spline_groundy( node.x, node.z ) + SPLINE_DRAW_LIFT;
			ImVec2 p;
			if ( !spline_project( node.x, ny, node.z, &p ) ) continue;
			if ( bSelected )
			{
				for ( int h = 1; h <= 2; h++ )
				{
					if ( !spline_handleshown( s, ni, h ) ) continue;
					const float hx = node.x + (h == 1 ? node.inX : node.outX);
					const float hz = node.z + (h == 1 ? node.inZ : node.outZ);
					ImVec2 a, b;
					if ( spline_projectline( node.x, ny, node.z, hx, spline_groundy( hx, hz ) + SPLINE_DRAW_LIFT, hz, &a, &b ) )
					{
						dl->AddLine( a, b, IM_COL32( 160, 220, 255, 200 ), 1.5f );
						dl->AddCircleFilled( b, 4.0f, IM_COL32( 160, 220, 255, 255 ) );
					}
				}
			}
			const bool bNodeSelected = bSelected && ni == g_iSplineNodeSelected;
			const float r = bNodeSelected ? 6.0f : 4.5f;
			ImU32 col = bSelected ? IM_COL32( 255, 240, 200, 255 ) : IM_COL32( 255, 220, 120, 160 );
			if ( node.junction ) col = IM_COL32( 80, 230, 255, 255 );
			dl->AddRectFilled( p - ImVec2( r, r ), p + ImVec2( r, r ), col );
			if ( bNodeSelected ) dl->AddRect( p - ImVec2( r + 3, r + 3 ), p + ImVec2( r + 3, r + 3 ), IM_COL32( 255, 255, 255, 255 ), 0.0f, 0, 2.0f );
		}
	}

	// where a dragged node will snap
	if ( iDragNode >= 0 && iSnapSpline >= 0 )
	{
		ImVec2 p;
		if ( spline_project( fSnapX, spline_groundy( fSnapX, fSnapZ ) + SPLINE_DRAW_LIFT, fSnapZ, &p ) )
			dl->AddCircle( p, 11.0f, IM_COL32( 80, 230, 255, 255 ), 20, 2.5f );
	}

	// a dragged node lined up north, south, east or west of nodes beside it (Ctrl held: not): a line from each
	if ( iDragNode >= 0 && iAxisGuides > 0 && iDragSpline < (int)g_Splines.size() && iDragNode < (int)g_Splines[ iDragSpline ].nodes.size() )
	{
		const sSplineNode& b = g_Splines[ iDragSpline ].nodes[ iDragNode ];
		const float by = spline_groundy( b.x, b.z ) + SPLINE_DRAW_LIFT;
		ImVec2 pa, pb;
		for ( int k = 0; k < iAxisGuides && k < 2; k++ )
		{
			const float ax = fAxisGuideX[ k ], az = fAxisGuideZ[ k ];
			if ( spline_projectline( ax, spline_groundy( ax, az ) + SPLINE_DRAW_LIFT, az, b.x, by, b.z, &pa, &pb ) )
				dl->AddLine( pa, pb, IM_COL32( 120, 255, 120, 255 ), 2.0f );
		}
		if ( spline_project( b.x, by, b.z, &pb ) )
			dl->AddCircle( pb, 11.0f, IM_COL32( 120, 255, 120, 255 ), 20, 2.5f );
	}

	dl->AddCallback( (ImDrawCallback)11, NULL ); // disable force render
	dl->PopClipRect();
}

// where a node dragged to the mouse would snap: a node of another spline (or this spline's other end), else another
// spline's curve; never the nodes already joined to it, nor the curves of the splines joined there
static void spline_findsnap( ImVec2 mouse )
{
	iSnapSpline = -1;
	iSnapNode = -1;
	const sSplineNode& dragged = g_Splines[ iDragSpline ].nodes[ iDragNode ];
	auto joinedHere = [&dragged]( const sSpline& s )
	{
		if ( !dragged.junction ) return false;
		for ( const sSplineNode& node : s.nodes ) if ( node.junction == dragged.junction ) return true;
		return false;
	};

	float best = SPLINE_SNAP_NODE;
	for ( int si = 0; si < (int)g_Splines.size(); si++ )
	{
		const sSpline& s = g_Splines[ si ];
		for ( int ni = 0; ni < (int)s.nodes.size(); ni++ )
		{
			if ( si == iDragSpline && ni == iDragNode ) continue;
			const sSplineNode& node = s.nodes[ ni ];
			if ( dragged.junction && node.junction == dragged.junction ) continue;
			// an end onto the spline's other end closes it
			if ( si == iDragSpline && !(s.nodes.size() > 2 && !s.closed && spline_isend( s, iDragNode ) && spline_isend( s, ni )) ) continue;
			ImVec2 p;
			if ( !spline_project( node.x, spline_groundy( node.x, node.z ) + SPLINE_DRAW_LIFT, node.z, &p ) ) continue;
			const float d = spline_distance2d( mouse, p );
			if ( d < best )
			{
				best = d;
				iSnapSpline = si;
				iSnapNode = ni;
				fSnapX = node.x; fSnapY = node.y; fSnapZ = node.z;
			}
		}
	}
	if ( iSnapSpline >= 0 ) return;

	best = SPLINE_SNAP_CURVE;
	for ( int si = 0; si < (int)g_Splines.size(); si++ )
	{
		if ( si == iDragSpline || joinedHere( g_Splines[ si ] ) ) continue;
		int hit = -1, seg = -1;
		float t = 0;
		if ( !spline_pickcurve( mouse, best, si, -1, &hit, &seg, &t ) ) continue;
		float x, z;
		spline_point( g_Splines[ si ], seg, t, &x, &z );
		ImVec2 p;
		if ( spline_project( x, spline_groundy( x, z ) + SPLINE_DRAW_LIFT, z, &p ) ) best = spline_distance2d( mouse, p );
		iSnapSpline = si;
		iSnapNode = -1;
		iSnapSeg = seg;
		fSnapT = t;
		fSnapX = x; fSnapZ = z;
		fSnapY = spline_groundy( x, z );
	}
}

// a drag's start: where the mouse was, and the dragged node's (or handle's) offset from the ground under it, so a node
// clicked off its centre doesn't jump to the mouse (or snap onto one nearby), and nothing moves until the mouse does
static ImVec2 vDragStart;
static float fDragOffsetX = 0.0f, fDragOffsetZ = 0.0f;
static bool bDragMoved = false;
static bool bDragPlacing = false; // the node dragged was just added: it goes to the ground where it is let go
static void spline_dragstart( const ImVec2& mouse )
{
	vDragStart = mouse;
	bDragMoved = false;
	bDragPlacing = false;
	fDragOffsetX = fDragOffsetZ = 0.0f;
	float x, y, z;
	if ( iDragNode < 0 || !spline_terrainpick( &x, &y, &z ) ) return;
	const sSplineNode& node = g_Splines[ iDragSpline ].nodes[ iDragNode ];
	float targetX = node.x, targetZ = node.z;
	if ( iDragHandle == 1 ) { targetX += node.inX; targetZ += node.inZ; }
	else if ( iDragHandle == 2 ) { targetX += node.outX; targetZ += node.outZ; }
	fDragOffsetX = targetX - x;
	fDragOffsetZ = targetZ - z;
}

// a dragged node (one being drawn too) snaps onto the line due north, south, east or west of a node beside it when it is
// within a few degrees of it, so roads can be laid on a grid: its neighbours along its spline, and along every spline
// joined to it there. East-west and north-south snap apart (a corner lines up with one neighbour each way), each to the
// nearest such line. Ctrl held leaves it where the mouse is. Returns how many lines it snapped to (the guides drawn)
#define SPLINE_AXIS_SNAP_DEGREES 4.0f
// the point snapped onto the lines through these nodes (their x and z): the guides, and each one's axis
static int spline_axissnapto( const std::vector<std::pair<float, float>>& beside, float* pX, float* pZ )
{
	iAxisGuides = 0;
	if ( ImGui::GetIO().KeyCtrl ) return 0;
	const float tolerance = sinf( SPLINE_AXIS_SNAP_DEGREES * 3.14159265f / 180.0f );
	float bestX = 1e30f, bestZ = 1e30f, snapX = *pX, snapZ = *pZ;
	int fromX = -1, fromZ = -1;
	for ( int k = 0; k < (int)beside.size(); k++ )
	{
		const float dx = *pX - beside[ k ].first, dz = *pZ - beside[ k ].second;
		const float len = sqrtf( dx * dx + dz * dz );
		if ( len < 1.0f ) continue;
		if ( fabsf( dz ) < len * tolerance ) { if ( fabsf( dz ) < bestZ ) { bestZ = fabsf( dz ); snapZ = beside[ k ].second; fromZ = k; } }
		else if ( fabsf( dx ) < len * tolerance ) { if ( fabsf( dx ) < bestX ) { bestX = fabsf( dx ); snapX = beside[ k ].first; fromX = k; } }
	}
	if ( fromZ >= 0 ) { *pZ = snapZ; fAxisGuideX[ iAxisGuides ] = beside[ fromZ ].first; fAxisGuideZ[ iAxisGuides ] = beside[ fromZ ].second; iAxisGuideAxis[ iAxisGuides ] = 1; iAxisGuides++; }
	if ( fromX >= 0 ) { *pX = snapX; fAxisGuideX[ iAxisGuides ] = beside[ fromX ].first; fAxisGuideZ[ iAxisGuides ] = beside[ fromX ].second; iAxisGuideAxis[ iAxisGuides ] = 0; iAxisGuides++; }
	return iAxisGuides;
}

static int spline_axissnap( int si, int ni, float* pX, float* pZ )
{
	iAxisGuides = 0;
	if ( ImGui::GetIO().KeyCtrl ) return 0;
	std::vector<std::pair<float, float>> beside;
	auto addNeighbours = [&beside]( const sSpline& s, int k )
	{
		const int n = (int)s.nodes.size();
		for ( int d = -1; d <= 1; d += 2 )
		{
			int j = k + d;
			if ( j < 0 || j >= n )
			{
				if ( !s.closed || n < 3 ) continue;
				j = (j + n) % n;
			}
			beside.push_back( std::make_pair( s.nodes[ j ].x, s.nodes[ j ].z ) );
		}
	};
	const sSpline& s = g_Splines[ si ];
	addNeighbours( s, ni );
	const int junction = s.nodes[ ni ].junction;
	if ( junction )
	{
		for ( const sSpline& o : g_Splines )
			for ( int k = 0; k < (int)o.nodes.size(); k++ )
				if ( o.nodes[ k ].junction == junction && !(&o == &s && k == ni) ) addNeighbours( o, k );
	}
	return spline_axissnapto( beside, pX, pZ );
}

// where spline sj's curve crosses a guide's line (x or z fixed), the crossing nearest (nearX, nearZ) and within reach of it:
// a node dropped onto another spline's curve (a T junction) keeps its line north, south, east or west of its neighbour
static bool spline_curvecrossing( int sj, int guide, float nearX, float nearZ, float reach, int* pSeg, float* pT, float* pX, float* pZ )
{
	if ( sj < 0 || sj >= (int)g_Splines.size() || guide < 0 || guide >= iAxisGuides ) return false;
	const sSpline& o = g_Splines[ sj ];
	const bool bAlongZ = iAxisGuideAxis[ guide ] == 1; // an east-west line: z fixed
	const float v = bAlongZ ? fAxisGuideZ[ guide ] : fAxisGuideX[ guide ];
	auto offset = [&]( int seg, float t ) { float x, z; spline_point( o, seg, t, &x, &z ); return (bAlongZ ? z : x) - v; };
	float best = reach * reach;
	bool bFound = false;
	const int steps = 48;
	for ( int seg = 0; seg < spline_segments( o ); seg++ )
	{
		float t0 = 0.0f, f0 = offset( seg, 0.0f );
		for ( int k = 1; k <= steps; k++ )
		{
			const float t1 = (float)k / steps, f1 = offset( seg, t1 );
			if ( (f0 <= 0.0f && f1 >= 0.0f) || (f0 >= 0.0f && f1 <= 0.0f) )
			{
				float a = t0, b = t1, fa = f0;
				for ( int i = 0; i < 24; i++ )
				{
					const float m = (a + b) * 0.5f, fm = offset( seg, m );
					if ( (fa <= 0.0f) == (fm <= 0.0f) ) { a = m; fa = fm; } else b = m;
				}
				const float t = (a + b) * 0.5f;
				float x, z;
				spline_point( o, seg, t, &x, &z );
				if ( bAlongZ ) z = v; else x = v;
				const float d = (x - nearX) * (x - nearX) + (z - nearZ) * (z - nearZ);
				if ( d < best ) { best = d; bFound = true; *pSeg = seg; *pT = t; *pX = x; *pZ = z; }
			}
			t0 = t1; f0 = f1;
		}
	}
	return bFound;
}

// a point snapped onto a spline's curve moved to where the curve crosses a guide's line (the one crossing nearest it), the
// other guide dropped; false (no guides kept) when no line crosses the curve nearby
#define SPLINE_AXIS_CURVE_REACH 600.0f
static bool spline_axisoncurve( int sj, int* pSeg, float* pT, float* pX, float* pZ )
{
	int bestGuide = -1, bestSeg = -1;
	float bestT = 0, bestX = 0, bestZ = 0, bestD = 1e30f;
	for ( int g = 0; g < iAxisGuides; g++ )
	{
		int seg;
		float t, x, z;
		if ( !spline_curvecrossing( sj, g, *pX, *pZ, SPLINE_AXIS_CURVE_REACH, &seg, &t, &x, &z ) ) continue;
		const float d = (x - *pX) * (x - *pX) + (z - *pZ) * (z - *pZ);
		if ( d < bestD ) { bestD = d; bestGuide = g; bestSeg = seg; bestT = t; bestX = x; bestZ = z; }
	}
	if ( bestGuide < 0 ) { iAxisGuides = 0; return false; }
	if ( bestGuide != 0 )
	{
		fAxisGuideX[ 0 ] = fAxisGuideX[ bestGuide ];
		fAxisGuideZ[ 0 ] = fAxisGuideZ[ bestGuide ];
		iAxisGuideAxis[ 0 ] = iAxisGuideAxis[ bestGuide ];
	}
	iAxisGuides = 1;
	*pSeg = bestSeg; *pT = bestT; *pX = bestX; *pZ = bestZ;
	return true;
}

// a Bezier node being drawn keeps its handles a third of the way to its neighbour (as spline_addend gives them) wherever it
// is dragged to, so a segment drawn straight (snapped north, south, east or west) is straight
static void spline_aimnew( int si, int ni )
{
	sSpline& s = g_Splines[ si ];
	if ( s.curve != SPLINE_CURVE_BEZIER || s.nodes.size() < 2 || (ni != 0 && ni != (int)s.nodes.size() - 1) ) return;
	sSplineNode& node = s.nodes[ ni ];
	const sSplineNode& next = s.nodes[ ni == 0 ? 1 : ni - 1 ];
	const float dx = (next.x - node.x) / 3.0f, dz = (next.z - node.z) / 3.0f;
	if ( ni == 0 ) { node.outX = dx; node.outZ = dz; node.inX = -dx; node.inZ = -dz; }
	else { node.inX = dx; node.inZ = dz; node.outX = -dx; node.outZ = -dz; }
}

static void spline_mouse( void )
{
	ImGuiIO& io = ImGui::GetIO();
	const ImVec2 mouse = io.MousePos;
	// ImGui's hovered window is the one under the mouse whichever window is drawn first this frame (the object library sets
	// bImGuiGotFocus only when it is drawn, after this)
	ImGuiWindow* pViewWindow = ImGui::FindWindowByName( TABEDITORNAME );
	ImGuiWindow* pHovered = GImGui->HoveredWindow;
	const bool bOverView = !pViewWindow || !pHovered || pHovered->RootWindow == pViewWindow->RootWindow;
	const bool bInView = bImGuiRenderTargetFocus && !bImGuiGotFocus && bOverView
		&& !ImGui::IsWindowHovered( ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem )
		&& mouse.x >= renderTargetAreaPos.x && mouse.y >= renderTargetAreaPos.y
		&& mouse.x < renderTargetAreaPos.x + renderTargetAreaSize.x && mouse.y < renderTargetAreaPos.y + renderTargetAreaSize.y;

	// a drag in progress follows the mouse until the button is let go, wherever the mouse is
	if ( iDragNode >= 0 && (iDragSpline >= (int)g_Splines.size() || iDragNode >= (int)g_Splines[ iDragSpline ].nodes.size()) )
	{
		iDragSpline = iDragNode = -1;
		iDragHandle = 0;
		iSnapSpline = iSnapNode = -1;
	}
	if ( iDragNode >= 0 )
	{
		sSpline& s = g_Splines[ iDragSpline ];
		float x, y, z;
		if ( io.MouseDown[0] && !bDragMoved && fabsf( mouse.x - vDragStart.x ) + fabsf( mouse.y - vDragStart.y ) >= 4.0f ) bDragMoved = true;
		if ( io.MouseDown[0] )
		{
			if ( bDragMoved && spline_terrainpick( &x, &y, &z ) )
			{
				x += fDragOffsetX;
				z += fDragOffsetZ;
				y = spline_groundy( x, z );
				if ( iDragHandle == 0 )
				{
					spline_findsnap( mouse );
					iAxisGuides = 0;
					if ( iSnapSpline >= 0 )
					{
						// onto another spline's curve (a T junction): where the curve crosses the line north, south, east or
						// west of a node beside it, when the mouse is near that line
						if ( iSnapNode < 0 )
						{
							float ax = x, az = z;
							if ( spline_axissnap( iDragSpline, iDragNode, &ax, &az ) )
							{
								float cx = fSnapX, cz = fSnapZ, ct = fSnapT;
								int cseg = iSnapSeg;
								if ( spline_axisoncurve( iSnapSpline, &cseg, &ct, &cx, &cz ) )
								{
									iSnapSeg = cseg; fSnapT = ct; fSnapX = cx; fSnapZ = cz;
									fSnapY = spline_groundy( cx, cz );
								}
							}
						}
						x = fSnapX; y = fSnapY; z = fSnapZ;
					}
					else
					{
						// it lines up north, south, east or west of a node beside it when near that line (Ctrl: not)
						if ( spline_axissnap( iDragSpline, iDragNode, &x, &z ) ) y = spline_groundy( x, z );
						// a node holding its height (or at a junction holding one) keeps it as it moves, unless it was just added
						float heldY = 0;
						if ( !bDragPlacing && spline_nodeheld( s.nodes[ iDragNode ], &heldY ) ) y = heldY;
					}
					spline_movenode( iDragSpline, iDragNode, x, y, z );
					if ( bDragPlacing ) spline_aimnew( iDragSpline, iDragNode );
				}
				else
				{
					sSplineNode& node = s.nodes[ iDragNode ];
					const float hx = x - node.x, hz = z - node.z;
					float* pThisX = (iDragHandle == 1) ? &node.inX : &node.outX;
					float* pThisZ = (iDragHandle == 1) ? &node.inZ : &node.outZ;
					float* pOtherX = (iDragHandle == 1) ? &node.outX : &node.inX;
					float* pOtherZ = (iDragHandle == 1) ? &node.outZ : &node.inZ;
					*pThisX = hx;
					*pThisZ = hz;
					if ( !(node.flags & SPLINE_NODE_BROKEN) )
					{
						const float len = sqrtf( hx * hx + hz * hz );
						float otherLen = sqrtf( (*pOtherX) * (*pOtherX) + (*pOtherZ) * (*pOtherZ) );
						if ( otherLen < 1.0f ) otherLen = len;
						if ( len > 0.001f ) { *pOtherX = -hx / len * otherLen; *pOtherZ = -hz / len * otherLen; }
					}
				}
				spline_modified();
			}
		}
		else
		{
			// let go: join the snap target
			if ( iDragHandle == 0 && iSnapSpline >= 0 )
			{
				if ( iSnapSpline == iDragSpline && iSnapNode >= 0 )
				{
					// an end on the other end: closed, the dragged end dropped
					s.closed = 1;
					s.nodes.erase( s.nodes.begin() + iDragNode );
					spline_cleanjunctions();
					g_iSplineNodeSelected = -1;
				}
				else
				{
					int sj = iSnapSpline, nj = iSnapNode;
					if ( nj < 0 )
					{
						nj = spline_insertnode( sj, iSnapSeg, fSnapT );
						// on a guide's line exactly (the curve's point found to a fraction of a unit)
						if ( iAxisGuides > 0 ) spline_movenode( sj, nj, fSnapX, fSnapY, fSnapZ );
					}
					spline_join( iDragSpline, iDragNode, sj, nj );
				}
				spline_modified();
			}
			iDragSpline = iDragNode = -1;
			iDragHandle = 0;
			iSnapSpline = iSnapNode = -1;
			iAxisGuides = 0;
		}
		return;
	}

	if ( !bInView || !io.MouseClicked[0] ) return;

	int si = -1, ni = -1, h = 0, seg = -1;
	float t = 0;

	// Connect mode: an end node of another spline joins this one with a new segment
	if ( bConnectMode )
	{
		bConnectMode = false;
		if ( g_iSplineSelected >= 0 && g_iSplineNodeSelected >= 0 && spline_picknode( ImVec2( mouse ), SPLINE_PICK_NODE, -1, -1, &si, &ni ) )
		{
			if ( si != g_iSplineSelected && spline_isend( g_Splines[ si ], ni ) && spline_isend( g_Splines[ g_iSplineSelected ], g_iSplineNodeSelected ) )
				spline_merge( g_iSplineSelected, g_iSplineNodeSelected, si, ni, false );
		}
		return;
	}

	// drawing (a node just added at an end of the selected spline): a click on another spline's node adds the next node
	// there joined to it, on another spline's curve too (a node is inserted on it), on this spline's other end closes it
	if ( bDrawing && g_iSplineSelected >= 0 && !io.KeyCtrl && !io.KeyAlt && !io.KeyShift )
	{
		const int sel = g_iSplineSelected;
		sSpline& s = g_Splines[ sel ];
		const bool bAtEnd = s.nodes.empty() || (g_iSplineNodeSelected >= 0 && spline_isend( s, g_iSplineNodeSelected ));
		if ( bAtEnd && !s.closed )
		{
			if ( spline_picknode( mouse, SPLINE_PICK_NODE, -1, -1, &si, &ni ) )
			{
				if ( si != sel )
				{
					const sSplineNode target = g_Splines[ si ].nodes[ ni ];
					const int at = spline_addend( sel, target.x, target.y, target.z );
					spline_join( sel, at, si, ni );
					g_iSplineNodeSelected = at;
					g_iSplineSegSelected = -1;
					return;
				}
				if ( s.nodes.size() > 2 && spline_isend( s, ni ) && ni != g_iSplineNodeSelected )
				{
					s.closed = 1;
					bDrawing = false;
					g_iSplineNodeSelected = -1;
					spline_modified();
					return;
				}
			}
			else if ( spline_pickcurve( mouse, SPLINE_PICK_CURVE, -1, sel, &si, &seg, &t ) )
			{
				// on the line north, south, east or west of the node drawn from, where the curve crosses it (a T junction on
				// a grid), when the mouse is near that line (Ctrl: not)
				bool bOnLine = false;
				float lx = 0, lz = 0, mx, my, mz;
				if ( !s.nodes.empty() && g_iSplineNodeSelected >= 0 && g_iSplineNodeSelected < (int)s.nodes.size() && spline_terrainpick( &mx, &my, &mz ) )
				{
					const std::vector<std::pair<float, float>> from( 1, std::make_pair( s.nodes[ g_iSplineNodeSelected ].x, s.nodes[ g_iSplineNodeSelected ].z ) );
					if ( spline_axissnapto( from, &mx, &mz ) )
					{
						spline_point( g_Splines[ si ], seg, t, &lx, &lz );
						int cseg = seg;
						float ct = t;
						if ( spline_axisoncurve( si, &cseg, &ct, &lx, &lz ) ) { seg = cseg; t = ct; bOnLine = true; }
					}
					iAxisGuides = 0;
				}
				const int nj = spline_insertnode( si, seg, t );
				if ( bOnLine ) spline_movenode( si, nj, lx, spline_groundy( lx, lz ), lz );
				const sSplineNode target = g_Splines[ si ].nodes[ nj ];
				const int at = spline_addend( sel, target.x, target.y, target.z );
				spline_join( sel, at, si, nj );
				g_iSplineNodeSelected = at;
				g_iSplineSegSelected = -1;
				return;
			}
		}
	}

	// a handle of the selected spline
	if ( spline_pickhandle( mouse, SPLINE_PICK_NODE, &ni, &h ) )
	{
		g_iSplineNodeSelected = ni;
		iDragSpline = g_iSplineSelected;
		iDragNode = ni;
		iDragHandle = h;
		if ( io.KeyAlt ) g_Splines[ iDragSpline ].nodes[ ni ].flags |= SPLINE_NODE_BROKEN;
		spline_dragstart( mouse );
		return;
	}

	// a node: Ctrl+click deletes it, Alt pulls it out of its junction, else it is dragged
	if ( spline_picknode( mouse, SPLINE_PICK_NODE, -1, -1, &si, &ni ) )
	{
		g_iSplineSelected = si;
		bDrawing = false;
		if ( io.KeyCtrl )
		{
			spline_deletenode( si, ni );
			return;
		}
		if ( io.KeyAlt && g_Splines[ si ].nodes[ ni ].junction )
		{
			g_Splines[ si ].nodes[ ni ].junction = 0;
			spline_cleanjunctions();
		}
		g_iSplineNodeSelected = ni;
		g_iSplineSegSelected = -1;
		iDragSpline = si;
		iDragNode = ni;
		iDragHandle = 0;
		spline_dragstart( mouse );
		return;
	}

	// Shift+click on the selected spline's curve inserts a node there
	if ( io.KeyShift && g_iSplineSelected >= 0 && spline_pickcurve( mouse, SPLINE_PICK_CURVE, g_iSplineSelected, -1, &si, &seg, &t ) )
	{
		bDrawing = false;
		g_iSplineNodeSelected = spline_insertnode( si, seg, t );
		if ( g_bSplineHoldNewNodes && g_Splines[ si ].kind == SPLINE_KIND_ROAD ) g_Splines[ si ].nodes[ g_iSplineNodeSelected ].flags |= SPLINE_NODE_HOLDHEIGHT;
		iDragSpline = si;
		iDragNode = g_iSplineNodeSelected;
		iDragHandle = 0;
		spline_dragstart( mouse );
		bDragPlacing = true;
		return;
	}

	// a click on a spline's curve selects it, and on the selected spline the segment between two nodes
	if ( spline_pickcurve( mouse, SPLINE_PICK_CURVE, -1, -1, &si, &seg, &t ) )
	{
		if ( si == g_iSplineSelected ) g_iSplineSegSelected = seg;
		else g_iSplineSegSelected = -1;
		g_iSplineSelected = si;
		g_iSplineNodeSelected = -1;
		bDrawing = false;
		return;
	}

	// the terrain: a new node at the end of the selected spline (or its start, with the first node selected), dragged while held
	float x, y, z;
	if ( !spline_terrainpick( &x, &y, &z ) ) return;
	if ( g_iSplineSelected < 0 ) g_iSplineSelected = spline_new();
	sSpline& s = g_Splines[ g_iSplineSelected ];
	if ( s.closed ) return;
	if ( s.kind == SPLINE_KIND_FILL && !s.nodes.empty() ) return; // a Fill Block is one point
	const int at = spline_addend( g_iSplineSelected, x, y, z );
	if ( g_bSplineHoldNewNodes && s.kind == SPLINE_KIND_ROAD ) s.nodes[ at ].flags |= SPLINE_NODE_HOLDHEIGHT;
	bDrawing = s.kind != SPLINE_KIND_FILL;
	g_iSplineNodeSelected = at;
	g_iSplineSegSelected = -1;
	iDragSpline = g_iSplineSelected;
	iDragNode = at;
	iDragHandle = 0;
	spline_dragstart( mouse );
	bDragPlacing = true;
	// lined up north, south, east or west at once, for a click let go without a drag (after the drag's start, so the node
	// still follows the mouse itself when it is dragged)
	float sx = x, sz = z;
	if ( spline_axissnap( g_iSplineSelected, at, &sx, &sz ) ) spline_movenode( g_iSplineSelected, at, sx, spline_groundy( sx, sz ), sz );
	spline_aimnew( g_iSplineSelected, at );
	spline_modified();
}

//
// The panel (Terrain Tools) and the editing in the 3D view
//

bool spline_iseditmode( void )
{
	return g_bSplineEditMode;
}

// the object library is picking an entity for a placement layer (while the panel is shown)
bool spline_librarypicking( void )
{
	return g_bLibraryPickEntity && ImGui::GetFrameCount() - g_iSplinePanelFrame <= 2;
}

// the terrain's paint brush leaving the roads and rivers alone (Paint Terrain, Keep Off Roads and Rivers): a bit for each
// material map texel a road or river painted and still shows, made again at the start of each stroke
static bool g_bSplinePaintKeep = false;
static std::vector<uint32_t> g_SplinePaintKeep;
static int g_iSplinePaintKeepFrame = -10;

static const uint32_t* spline_paintkeepbits( void )
{
	const int frame = ImGui::GetFrameCount();
	if ( frame - g_iSplinePaintKeepFrame > 1 )
	{
		// a texel painted over since its bake is the brush's again
		g_SplinePaintKeep.assign( SPLINE_MAP_SIZE * SPLINE_MAP_SIZE / 32, 0 );
		const uint8_t* pM = GGTerrain::GGTerrain_GetMaterialMap();
		for ( const sSpline& s : g_Splines )
		{
			for ( const sSplineBakeTexel& b : s.baked )
			{
				if ( !(b.flags & SPLINE_TEXEL_MATERIAL) || b.x >= SPLINE_MAP_SIZE || b.z >= SPLINE_MAP_SIZE ) continue;
				const uint32_t mIndex = b.z * SPLINE_MAP_SIZE + b.x;
				if ( pM && pM[ mIndex ] == b.matAfter ) g_SplinePaintKeep[ mIndex >> 5 ] |= 1u << (mIndex & 31);
			}
		}
	}
	g_iSplinePaintKeepFrame = frame;
	return g_SplinePaintKeep.data();
}

bool spline_paintkeep( void )
{
	return g_bSplinePaintKeep;
}

void spline_setpaintkeep( bool bOn )
{
	g_bSplinePaintKeep = bOn;
	GGTerrain::GGTerrain_SetPaintKeep( bOn ? spline_paintkeepbits : nullptr );
	if ( !bOn ) std::vector<uint32_t>().swap( g_SplinePaintKeep );
}

// the terrain's sculpt brush leaving the roads' carriageways and the rivers' beds alone (Sculpt Terrain, Keep Off Roads and
// Rivers): a bit for each height map texel of one whose bake still shows, made again at the start of each stroke. Their
// shoulders and banks are the brush's; the next bake blends them from the road to the ground the brush left.
static bool g_bSplineSculptKeep = false;
static std::vector<uint32_t> g_SplineSculptKeep;
static int g_iSplineSculptKeepFrame = -10;

static const uint32_t* spline_sculptkeepbits( void )
{
	const int frame = ImGui::GetFrameCount();
	if ( frame - g_iSplineSculptKeepFrame > 1 )
	{
		// a texel sculpted since its bake is the brush's again
		g_SplineSculptKeep.assign( SPLINE_MAP_SIZE * SPLINE_MAP_SIZE / 32, 0 );
		const float* pH = GGTerrain::GGTerrain_GetHeightEditMap();
		const uint8_t* pT = GGTerrain::GGTerrain_GetHeightEditTypeMap();
		for ( const sSpline& s : g_Splines )
		{
			for ( const sSplineBakeTexel& b : s.baked )
			{
				if ( !(b.flags & SPLINE_TEXEL_CARRIAGEWAY) || !(b.flags & SPLINE_TEXEL_HEIGHT) || b.x >= SPLINE_MAP_SIZE || b.z >= SPLINE_MAP_SIZE ) continue;
				const uint32_t hIndex = (SPLINE_MAP_SIZE - 1 - b.z) * SPLINE_MAP_SIZE + b.x;
				if ( !pH || !pT || pH[ hIndex ] != b.heightAfter || pT[ hIndex ] != b.typeAfter ) continue;
				const uint32_t index = b.z * SPLINE_MAP_SIZE + b.x;
				g_SplineSculptKeep[ index >> 5 ] |= 1u << (index & 31);
			}
		}
	}
	g_iSplineSculptKeepFrame = frame;
	return g_SplineSculptKeep.data();
}

bool spline_sculptkeep( void )
{
	return g_bSplineSculptKeep;
}

void spline_setsculptkeep( bool bOn )
{
	g_bSplineSculptKeep = bOn;
	GGTerrain::GGTerrain_SetSculptKeep( bOn ? spline_sculptkeepbits : nullptr );
	if ( !bOn ) std::vector<uint32_t>().swap( g_SplineSculptKeep );
}

// The grass and tree brushes leaving the roads' and rivers' margins alone (Paint Grass and Paint Trees, Keep Off Roads and
// Rivers), told by the grass and tree modules what each brush frame touched (GGGrass_SetPaintHook, GGTrees_SetPaintHook).
// Grass: a texel a bake cleared (Clear Grass) or planted (a river's banks) that the brush just changed takes the bake's
// value again, and what the brush put there becomes the bake's before. So the stroke never shows in the margin, and
// lowering Clear Grass, which bakes the road again (spline_restore putting the before back where the bake's value still
// stands), uncovers the painted grass up to the new margin. Trees: one the brush showed or added within Clear Trees is
// hidden and recorded as the bake hides them (spline_bakeshape), shown again the same way when the margin shrinks.
static bool g_bSplineGrassKeep = true, g_bSplineTreeKeep = true;

static void spline_keepoffgrass( int minX, int minZ, int maxX, int maxZ )
{
	if ( !g_bSplineGrassKeep ) return;
	uint8_t* pG = GGGrass::GGGrass_GetGrassMap();
	if ( !pG ) return;
	for ( sSpline& s : g_Splines )
	{
		if ( s.baked.empty() ) continue;
		spline_bakedbounds( s );
		if ( s.bakedBounds[2] < minX || s.bakedBounds[0] > maxX || s.bakedBounds[3] < minZ || s.bakedBounds[1] > maxZ ) continue;
		for ( sSplineBakeTexel& b : s.baked )
		{
			if ( !(b.flags & SPLINE_TEXEL_GRASS) || b.x < minX || b.x > maxX || b.z < minZ || b.z > maxZ ) continue;
			const uint32_t mIndex = (uint32_t)b.z * SPLINE_MAP_SIZE + b.x;
			if ( (pG[ mIndex ] & 0x7F) == (b.grassAfter & 0x7F) ) continue;
			b.grassBefore = pG[ mIndex ];
			pG[ mIndex ] = (pG[ mIndex ] & 0x80) | (b.grassAfter & 0x7F);
		}
	}
}

static void spline_keepofftrees( float minX, float minZ, float maxX, float maxZ )
{
	if ( !g_bSplineTreeKeep ) return;
	std::vector<GGTrees::GGTreeSlot> trees;
	GGTrees::GGTrees_GetTreesInRect( minX, minZ, maxX, maxZ, trees, true ); // as a road's bake (spline_bakeroad)
	if ( trees.empty() ) return;
	std::vector<char> done( trees.size(), 0 );
	const float rect[4] = { minX, minZ, maxX, maxZ };
	bool bAny = false;
	for ( sSpline& s : g_Splines )
	{
		if ( s.baked.empty() || (s.kind != SPLINE_KIND_ROAD && s.kind != SPLINE_KIND_RIVER) ) continue;
		spline_ensureline( s );
		if ( s.bakedLine.empty() ) continue;
		float pad = 0;
		for ( const sSplineBakeSample& p : s.bakedLine ) pad = std::max( pad, p.pad );
		const float reach = s.bakedHalfCore + pad + s.bakedTreeMargin + 200.0f;
		float b[4];
		spline_bounds( s, reach, b );
		if ( !spline_overlap( b, rect ) ) continue;
		// the trunk's distance from the line by its samples (a quarter texel apart; every fourth, a texel, with half of that allowed)
		const float texel = GGTerrain::GGTerrain_GetEditableSize() * 2.0f / SPLINE_MAP_SIZE;
		for ( size_t ti = 0; ti < trees.size(); ti++ )
		{
			if ( done[ ti ] ) continue;
			const GGTrees::GGTreeSlot& tree = trees[ ti ];
			if ( tree.data & GGTrees::GGTREES_FLAG_KEEPFROMROADS ) continue; // a street tree kept from roads
			if ( tree.trunkX < b[0] || tree.trunkX > b[2] || tree.trunkZ < b[1] || tree.trunkZ > b[3] ) continue;
			float best2 = FLT_MAX, bestPad = 0;
			for ( size_t i = 0; i < s.bakedLine.size(); i += 4 )
			{
				const sSplineBakeSample& p = s.bakedLine[i];
				const float dx = p.x - tree.trunkX, dz = p.z - tree.trunkZ, d2 = dx * dx + dz * dz;
				if ( d2 < best2 ) { best2 = d2; bestPad = p.pad; }
			}
			if ( sqrtf( best2 ) - texel * 0.5f > s.bakedHalfCore + bestPad + s.bakedTreeMargin + tree.diameter * 0.5f ) continue;
			GGTrees::GGTrees_HideTree( tree.id );
			sSplineBakeTree record;
			record.id = tree.id;
			record.x = tree.x;
			record.z = tree.z;
			record.data = tree.data;
			s.bakedTrees.push_back( record );
			done[ ti ] = 1;
			bAny = true;
		}
	}
	if ( bAny ) GGTrees::GGTrees_RefreshRect( minX, minZ, maxX, maxZ );
}

bool spline_grasskeep( void )
{
	return g_bSplineGrassKeep;
}

void spline_setgrasskeep( bool bOn )
{
	g_bSplineGrassKeep = bOn;
}

bool spline_treekeep( void )
{
	return g_bSplineTreeKeep;
}

void spline_settreekeep( bool bOn )
{
	g_bSplineTreeKeep = bOn;
}

static float fRowLabelX = 0, fRowFieldX = 0, fRowRight = 0;

// the rows' columns from where the cursor is now (under a heading, indented with it)
static void spline_rowcolumns( void )
{
	fRowLabelX = ImGui::GetCursorPosX();
	fRowFieldX = fRowLabelX + ImGui::CalcTextSize( "Steep Flow Speed" ).x + 12.0f;
	fRowRight = ImGui::GetWindowContentRegionMax().x - 10.0f;
	if ( fRowRight < fRowFieldX + 60.0f ) fRowRight = fRowFieldX + 60.0f;
}

// a group of rows under a heading, opened and closed on its own; its rows keep the heading's columns (not indented, so
// the fields keep their width)
static bool spline_rowgroup( const char* pLabel )
{
	ImGui::SetCursorPosX( fRowLabelX );
	return ImGui::TreeNodeEx( pLabel, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_NoTreePushOnOpen );
}

// a row: its label, then the next item from the field column to the right edge
static void spline_row( const char* pLabel )
{
	ImGui::SetCursorPosX( fRowLabelX );
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted( pLabel );
	ImGui::SameLine();
	ImGui::SetCursorPosX( fRowFieldX );
	ImGui::SetNextItemWidth( fRowRight - fRowFieldX );
}

// a length in units shown in metres
static bool spline_rowmetres( const char* pLabel, const char* pId, float* pUnits, float minM, float maxM, const char* pFormat = "%.1f m" )
{
	spline_row( pLabel );
	float m = *pUnits / SPLINE_UNITS_PER_M;
	if ( !ImGui::SliderFloat( pId, &m, minM, maxM, pFormat ) ) return false;
	*pUnits = m * SPLINE_UNITS_PER_M;
	return true;
}

// the Paint palette's entry iL: its picture (loaded here as the palette loads it, if the palette hasn't been shown yet) and
// the texture slot it paints; false for an empty entry
static bool spline_paletteentry( int iL, int* pImage, int* pSlot )
{
	if ( t.visuals.sTerrainTextures[ iL ] == "" ) return false;
	const bool bPaletteShown = sTerrainTexturesID[ 0 ] > 0;
	const int image = bPaletteShown ? sTerrainTexturesID[ iL ] : t.terrain.imagestartindex + 80 + iL;
	*pSlot = bPaletteShown ? sTerrainSelectionID[ iL ] : iL;
	if ( image <= 0 ) return false;
	// a texture whose picture won't load is tried once, not every frame (each try reads the whole file), until its path changes
	static std::string failed[ 32 ];
	if ( ImageExist( image ) == 0 && failed[ iL ] == t.visuals.sTerrainTextures[ iL ].Get() ) return false;
	if ( ImageExist( image ) == 0 )
	{
		image_setlegacyimageloading( true );
		SetMipmapNum( 1 );
		// the compressed version of an "(uncompressed)" texture loads quicker
		char path[ MAX_PATH ];
		strcpy_s( path, MAX_PATH, t.visuals.sTerrainTextures[ iL ].Get() );
		const int len = (int)strlen( path ) - (int)strlen( " (uncompressed).dds" );
		if ( len > 0 )
		{
			path[ len ] = 0;
			strcat_s( path, MAX_PATH, ".dds" );
			if ( FileExist( path ) == 0 ) strcpy_s( path, MAX_PATH, t.visuals.sTerrainTextures[ iL ].Get() );
		}
		LoadImage( path, image, 0, g.gdividetexturesize );
		SetMipmapNum( -1 );
		image_setlegacyimageloading( false );
	}
	*pImage = image;
	if ( ImageExist( image ) == 0 )
	{
		failed[ iL ] = t.visuals.sTerrainTextures[ iL ].Get();
		return false;
	}
	failed[ iL ].clear();
	return true;
}

// a terrain texture slot (stored + 1): the texture's picture, which opens the palette's textures as a grid to pick from
static void spline_rowtexture( const char* pLabel, const char* pId, int* pSlot, float w )
{
	const float size = ImGui::GetFontSize() * 2.6f;
	const float cell = ImGui::GetFontSize() * 4.0f;
	int current = -1, currentImage = 0;
	for ( int iL = 0; iL < 32; iL++ )
	{
		int image = 0, slot = 0;
		if ( spline_paletteentry( iL, &image, &slot ) && slot == *pSlot - 1 ) { current = iL; currentImage = image; break; }
	}

	ImGui::SetCursorPosX( fRowLabelX );
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted( pLabel );
	ImGui::SameLine();
	ImGui::SetCursorPosX( fRowFieldX );
	char popup[ 64 ];
	sprintf_s( popup, 64, "Textures%s", pId );
	ImGui::PushID( pId );
	bool bOpen = false;
	if ( current >= 0 )
	{
		ImGui::SetBlurMode( true );
		bOpen = ImGui::ImgBtn( currentImage, ImVec2( size, size ), ImColor( 0, 0, 0, 255 ), ImColor( 220, 220, 220, 220 ), ImColor( 255, 255, 255, 255 ), ImColor( 180, 180, 160, 255 ), -1, 0, 0, 0, false, false, false, false, false, true );
		ImGui::SetBlurMode( false );
	}
	else
	{
		bOpen = ImGui::StyleButton( "None##picker", ImVec2( size, size ) );
	}
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Click to pick a texture" );
	ImGui::SameLine();
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted( current >= 0 ? t.visuals.sTerrainTexturesName[ current ].Get() : "None" );
	if ( bOpen ) ImGui::OpenPopup( popup );
	if ( ImGui::BeginPopup( popup ) )
	{
		if ( ImGui::StyleButton( "None##pickernone", ImVec2( cell * 4.0f + 18.0f, 0 ) ) ) { *pSlot = 0; ImGui::CloseCurrentPopup(); }
		if ( ImGui::StyleButton( "The Paint Tool's Texture##pickerpaint", ImVec2( cell * 4.0f + 18.0f, 0 ) ) ) { *pSlot = iCurrentTextureForPaint + 1; ImGui::CloseCurrentPopup(); }
		int column = 0;
		ImGui::SetBlurMode( true );
		for ( int iL = 0; iL < 32; iL++ )
		{
			int image = 0, slot = 0;
			if ( !spline_paletteentry( iL, &image, &slot ) ) continue;
			ImGui::PushID( iL );
			if ( ImGui::ImgBtn( image, ImVec2( cell, cell ), ImColor( 0, 0, 0, 255 ), ImColor( 220, 220, 220, 220 ), ImColor( 255, 255, 255, 255 ), ImColor( 180, 180, 160, 255 ), -1, 0, 0, 0, false, false, false, false, false, true ) )
			{
				*pSlot = slot + 1;
				ImGui::CloseCurrentPopup();
			}
			if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", t.visuals.sTerrainTexturesName[ iL ].Get() );
			ImGui::PopID();
			if ( ++column % 4 ) ImGui::SameLine();
		}
		ImGui::SetBlurMode( false );
		ImGui::EndPopup();
	}
	ImGui::PopID();
}

// the placement layers of a road or a river
static void spline_rowlayers( sSpline& s, float w )
{
	const bool bOpen = ImGui::TreeNodeEx( "Layers##splinelayers", ImGuiTreeNodeFlags_DefaultOpen );
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Entities placed along it at a spacing: streetlights, rocks, posts, anything. They are the spline's own: placed again when it changes, wherever they were moved to, until detached (Detach Entities here, or Detach from Road on one selected)" );
	if ( !bOpen ) return;
	spline_rowcolumns();
	ImGui::SetCursorPosX( fRowLabelX );
	if ( ImGui::Checkbox( "Lock Placed Entities##splinelockplaced", &g_bSplineLockPlaced ) ) spline_sweepowned();
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Every spline's placed entities locked in the editor (their move, turn and scale read only), so the entity tools can't move them by accident. Off: they can be moved, but a spline placing again puts its own back where they go" );
	int remove = -1;
	bool bRemoveDetaches = false;
	for ( int li = 0; li < (int)s.layers.size(); li++ )
	{
		sSplineLayer& layer = s.layers[ li ];
		int placedHere = 0, skippedHere = 0;
		for ( const sSplinePlaced& placed : s.placed ) if ( placed.layer == li ) placedHere++;
		for ( const sSplineSkip& skip : s.skipped ) if ( skip.layer == li ) skippedHere++;
		const char* pName = strrchr( layer.entity, '\\' );
		pName = pName ? pName + 1 : (layer.entity[0] ? layer.entity : "no entity");
		char label[ 400 ];
		if ( skippedHere ) sprintf_s( label, 400, "%d: %s (%d placed, %d detached)###splinelayer%d", li + 1, pName, placedHere, skippedHere, li );
		else sprintf_s( label, 400, "%d: %s (%d placed)###splinelayer%d", li + 1, pName, placedHere, li );
		ImGui::SetCursorPosX( fRowLabelX );
		if ( !ImGui::TreeNodeEx( label, 0 ) ) continue;
		ImGui::PushID( li );
		bool bOn = layer.enabled != 0;
		ImGui::SetCursorPosX( fRowFieldX );
		if ( ImGui::Checkbox( "On##layeron", &bOn ) ) layer.enabled = bOn ? 1 : 0;
		bool bFrozen = layer.frozen != 0;
		ImGui::SameLine();
		if ( ImGui::Checkbox( "Freeze##layerfrozen", &bFrozen ) ) layer.frozen = bFrozen ? 1 : 0;
		if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Keep this layer's entities as they are: they are no longer placed again when the road or the layer changes, so you can edit them one by one" );
		spline_row( "Entity" );
		ImGui::InputText( "##layerentity", layer.entity, 260 );
		// the object library, picking: the clicked entity comes back here
		const ImGuiID pickID = ImGui::GetID( "##layerlibrarypick" );
		if ( iSelectedLibraryStingReturnID == (int)pickID )
		{
			strcpy_s( layer.entity, 260, sSelectedLibrarySting.Get() );
			iSelectedLibraryStingReturnID = -1;
			sSelectedLibrarySting = "";
			g_bLibraryPickEntity = false;
			spline_modified();
		}
		ImGui::SetCursorPosX( fRowFieldX );
		const float half = (fRowRight - fRowFieldX) * 0.5f - 2.0f;
		if ( ImGui::StyleButton( "Library...##layerlibrary", ImVec2( half, 0 ) ) )
		{
			bExternal_Entities_Window = true;
			iDisplayLibraryType = 0;
			iDisplayLibrarySubType = 0;
			iLibraryStingReturnToID = (int)pickID;
			g_bLibraryPickEntity = true;
		}
		if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Pick the entity in the object library: click one and it comes back here" );
		ImGui::SameLine();
		if ( ImGui::StyleButton( "File...##layerchoose", ImVec2( half, 0 ) ) )
		{
			char pStart[ MAX_PATH ] = "entitybank\\";
			GG_GetRealPath( pStart, 0 );
			char pFull[ MAX_PATH ];
			if ( !_fullpath( pFull, pStart, MAX_PATH ) ) strcpy_s( pFull, MAX_PATH, pStart );
			// the dialog leaves the current folder where the file was picked: put back, as every path here is from it
			cstr tOldDir = GetDir();
			const char* pChosen = noc_file_dialog_open( NOC_FILE_DIALOG_OPEN, "Entity\0*.fpe\0", pFull, NULL, true, "Choose an Entity" );
			SetDir( tOldDir.Get() );
			if ( pChosen )
			{
				char pLower[ MAX_PATH ];
				strcpy_s( pLower, MAX_PATH, pChosen );
				_strlwr_s( pLower, MAX_PATH );
				const char* pBank = strstr( pLower, "entitybank\\" );
				if ( pBank ) strcpy_s( layer.entity, 260, pChosen + (pBank - pLower) + strlen( "entitybank\\" ) );
			}
		}
		if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Choose an entity file (.fpe) in the entity bank" );
		spline_row( "Name" );
		const char* pDesc = spline_entitydesc( layer.entity );
		ImGui::InputTextWithHint( "##layername", pDesc[0] ? pDesc : "the entity's name", layer.name, 64 );
		if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Each placed one is named the entity's own name (shown greyed), or this if set, with __01, __02 ... after it, numbered on from the highest of that name already in the level" );
		spline_rowmetres( "Spacing", "##layerspacing", &layer.spacing, 1.0f, 200.0f );
		spline_rowmetres( "Start", "##layerstart", &layer.start, 0.0f, 200.0f );
		const char* sides[] = { "Both", "Left", "Right", "Alternate", "Centre" };
		spline_row( "Side" );
		ImGui::Combo( "##layerside", &layer.side, sides, 5 );
		spline_rowmetres( layer.side == SPLINE_SIDE_CENTRE ? "Across" : "From the Edge", "##layeroffset", &layer.offset, -20.0f, 40.0f );
		if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", layer.side == SPLINE_SIDE_CENTRE ? "How far right of the centre (left if less than 0)" : "How far out from the road's edge (in if less than 0)" );
		const char* faces[] = { "Mirrored per Side", "Along", "Random" };
		spline_row( "Facing" );
		ImGui::Combo( "##layerfacing", &layer.facing, faces, 3 );
		if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Mirrored per Side: the right side faces along the spline, the left side back (a lamp's arm reaches over the road from both sides; cars on Both sides, From the Edge less than 0, drive on the right).\nAlong: all face along it. Random: any way." );
		spline_row( "Extra Turn" );
		ImGui::SliderFloat( "##layerturn", &layer.turn, -180.0f, 180.0f, "%.0f deg" );
		spline_rowmetres( "Height", "##layerheight", &layer.height, -5.0f, 10.0f, "%.2f m" );
		bool bSlope = layer.followSlope != 0;
		ImGui::SetCursorPosX( fRowFieldX );
		if ( ImGui::Checkbox( "Follow Slope##layerslope", &bSlope ) ) layer.followSlope = bSlope ? 1 : 0;
		if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Tilt each to the ground under it (decals, drain covers, flat things); off keeps them upright (lamps, posts)" );
		const char* flats[] = { "No (as Modelled)", "Yes", "Yes, Flipped" };
		spline_row( "Lay Flat" );
		ImGui::Combo( "##layerlayflat", &layer.layFlat, flats, 3 );
		if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "For a model that stands up (a wall decal): turned onto its back to lie on the ground, before the slope's tilt.\nFlipped if it lies face down (you see it from below only)." );
		spline_row( "Scale" );
		float scale[2] = { layer.scaleMin, layer.scaleMax };
		if ( ImGui::SliderFloat2( "##layerscale", scale, 10.0f, 400.0f, "%.0f %%" ) ) { layer.scaleMin = std::min( scale[0], scale[1] ); layer.scaleMax = std::max( scale[0], scale[1] ); }
		if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Each is scaled at random between the two" );
		spline_rowmetres( "Jitter Along", "##layerjitter", &layer.jitter, 0.0f, 20.0f );
		if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Each moved up to this far along the spline, either way, at random" );
		spline_rowmetres( "Jitter Across", "##layerjitteracross", &layer.jitterAcross, 0.0f, 20.0f );
		if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Each moved up to this far across it, either side, at random (with Side Centre and half the road's width, spread over both lanes)" );
		spline_rowmetres( "Keep Apart", "##layerkeepapart", &layer.keepApart, 0.0f, 100.0f );
		if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "None placed this close to one of the same entity another spline placed (where roads meet or run side by side); 0 to allow any" );
		if ( s.kind == SPLINE_KIND_RIVER )
		{
			spline_row( "Only in Rapids" );
			ImGui::SliderFloat( "##layerrapids", &layer.minTurbulence, 0.0f, 1.0f, "%.2f" );
			if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Only where the water is at least this turbulent (0 anywhere): rocks in the rapids" );
		}
		if ( skippedHere )
		{
			ImGui::SetCursorPosX( fRowFieldX );
			if ( ImGui::StyleButton( "Fill Detached Places##layerfill", ImVec2( fRowRight - fRowFieldX, 0 ) ) )
			{
				std::vector<sSplineSkip> others;
				for ( const sSplineSkip& skip : s.skipped ) if ( skip.layer != li ) others.push_back( skip );
				s.skipped.swap( others );
				s.placedSignature = 0; // placed again, with one in each place again
				spline_modified();
			}
			if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Place this layer's entity again where one was detached (the detached ones stay as they are)" );
		}
		ImGui::SetCursorPosX( fRowFieldX );
		if ( ImGui::StyleButton( "Detach Entities##layerdetach", ImVec2( fRowRight - fRowFieldX, 0 ) ) ) { remove = li; bRemoveDetaches = true; }
		if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Leave this layer's entities in the level as ordinary ones, where they are (the spline no longer moves or removes them), and remove the layer" );
		ImGui::SetCursorPosX( fRowFieldX );
		if ( ImGui::StyleButton( "Remove Layer##layerremove", ImVec2( fRowRight - fRowFieldX, 0 ) ) ) remove = li;
		if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Remove the layer and the entities it placed (a frozen layer's stay, as ordinary entities)" );
		ImGui::PopID();
		ImGui::TreePop();
	}
	if ( remove >= 0 )
	{
		// its entities go with it, but a frozen layer's (and Detach Entities') stay as ordinary entities
		if ( !s.layers[ remove ].frozen && !bRemoveDetaches ) spline_unplace( s, remove );
		std::vector<int> remap( s.layers.size() );
		for ( int li = 0; li < (int)s.layers.size(); li++ ) remap[ li ] = li < remove ? li : (li == remove ? -1 : li - 1);
		spline_retag( s, remap );
		s.layers.erase( s.layers.begin() + remove );
		spline_modified();
	}
	ImGui::SetCursorPosX( fRowLabelX );
	if ( ImGui::StyleButton( "Add Layer##splineaddlayer", ImVec2( w * 0.45f, 0 ) ) )
	{
		s.layers.push_back( spline_newlayer( s ) );
		spline_modified();
	}
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", s.kind == SPLINE_KIND_ROAD ? "A new empty layer, 30.8 m apart on both sides: choose its entity (streetlights, posts, anything); it places nothing until then" : "A new layer for rocks or plants along the banks: choose its entity" );
	ImGui::TreePop();
}

//
// Presets
//

// a road's or a river's preset (Roads and Rivers' Preset list): its settings, textures and layers, in a form any level's
// paint palette and entity bank can take. Built in, and the user's own in editors\splinepresets.txt (Save as Preset)
struct sSplinePreset
{
	std::string name;
	int kind = SPLINE_KIND_ROAD;
	bool bUser = false;
	sSplineRoad road;
	sSplineRiver river;
	std::string textures[2]; // a road's carriageway and shoulders, a river's bed and banks: candidates
	std::vector<sSplineLayer> layers;
	std::vector<std::string> entities; // each layer's entity: candidates
};
static std::vector<sSplinePreset> g_SplinePresets; // the built-in ones, the user's in place of one of the same name, and the user's others
static std::vector<sSplinePreset> g_SplineBuiltInPresets;
static std::vector<sSplinePreset> g_SplineUserPresets;
static bool g_bSplinePresetsLoaded = false;
#define SPLINE_PRESET_FILE "editors\\splinepresets.txt"

static const char* g_pSplineBuiltInPresets =
	"[road: Footpath]\n"
	"width = 1.5\n"
	"shoulder = 0.8\n"
	"smoothing = 6\n"
	"maxgrade = 35\n"
	"crown = 0\n"
	"grassmargin = 0.3\n"
	"treemargin = 0.6\n"
	"texture = mat28, kind:dirt\n"
	"edgetexture = none\n"
	"\n"
	"[road: Jungle Trail]\n"
	"width = 2.5\n"
	"shoulder = 1.2\n"
	"smoothing = 12\n"
	"maxgrade = 25\n"
	"crown = 0\n"
	"grassmargin = 0.5\n"
	"treemargin = 1.2\n"
	"texture = mat10, kind:dirt\n"
	"edgetexture = none\n"
	"layer = Puddles\n"
	"entity = Max Collection\\Cellar\\Small Puddle.fpe | find:puddle\n"
	"spacing = 30\n"
	"start = 10\n"
	"side = centre\n"
	"offset = 0\n"
	"facing = random\n"
	"height = 0.02\n"
	"scale = 60, 110\n"
	"jitteralong = 12\n"
	"jitteracross = 0.6\n"
	"followslope = 1\n"
	"\n"
	"[road: Dirt Track]\n"
	"width = 3.5\n"
	"shoulder = 1.5\n"
	"smoothing = 20\n"
	"maxgrade = 18\n"
	"crown = 0.03\n"
	"grassmargin = 0.6\n"
	"treemargin = 1.5\n"
	"texture = mat28, kind:dirt\n"
	"edgetexture = none\n"
	"layer = Puddles\n"
	"entity = Max Collection\\Cellar\\Small Puddle.fpe | find:puddle\n"
	"spacing = 45\n"
	"start = 15\n"
	"side = centre\n"
	"offset = 0\n"
	"facing = random\n"
	"height = 0.02\n"
	"scale = 60, 120\n"
	"jitteralong = 18\n"
	"jitteracross = 1\n"
	"followslope = 1\n"
	"\n"
	"[road: Jungle Road]\n"
	"width = 5\n"
	"shoulder = 2\n"
	"smoothing = 30\n"
	"maxgrade = 15\n"
	"crown = 0.05\n"
	"grassmargin = 1.2\n"
	"treemargin = 3\n"
	"texture = mat15, mat16, kind:dirt\n"
	"edgetexture = mat10, kind:dirt\n"
	"layer = Puddles\n"
	"entity = Max Collection\\Cellar\\Puddle.fpe | find:puddle\n"
	"spacing = 40\n"
	"start = 12\n"
	"side = centre\n"
	"offset = 0\n"
	"facing = random\n"
	"height = 0.02\n"
	"scale = 70, 130\n"
	"jitteralong = 15\n"
	"jitteracross = 1.5\n"
	"followslope = 1\n"
	"\n"
	"[road: Gravel Road]\n"
	"width = 5\n"
	"shoulder = 1.5\n"
	"smoothing = 40\n"
	"maxgrade = 12\n"
	"crown = 0.08\n"
	"grassmargin = 0.8\n"
	"treemargin = 2\n"
	"texture = gravel, mat31, mat23, kind:stone\n"
	"edgetexture = mat28, kind:dirt\n"
	"\n"
	"[road: Country Road]\n"
	"width = 6\n"
	"shoulder = 1.5\n"
	"smoothing = 60\n"
	"maxgrade = 10\n"
	"crown = 0.1\n"
	"grassmargin = 1\n"
	"treemargin = 2.5\n"
	"texture = asphalt, tarmac, mat23, kind:stone\n"
	"edgetexture = gravel, mat31, kind:stone\n"
	"centreline = dashed\n"
	"dash = 2\n"
	"gap = 6\n"
	"wear = 0.5\n"
	"junctions = stop\n"
	"layer = Patches\n"
	"entity = find:pothole | find:roadpatch | find:asphaltpatch | Basement Collection\\Decals\\Concrete - Patch 1.fpe\n"
	"spacing = 55\n"
	"start = 20\n"
	"side = centre\n"
	"offset = 0\n"
	"facing = random\n"
	"height = 0.01\n"
	"scale = 70, 130\n"
	"jitteralong = 25\n"
	"jitteracross = 1.8\n"
	"followslope = 1\n"
	"layflat = 1\n"
	"\n"
	"[road: Main Road]\n"
	"width = 8\n"
	"shoulder = 2\n"
	"smoothing = 80\n"
	"maxgrade = 8\n"
	"crown = 0.12\n"
	"grassmargin = 1.5\n"
	"treemargin = 3\n"
	"texture = asphalt, tarmac, mat23, kind:stone\n"
	"edgetexture = gravel, mat31, kind:stone\n"
	"centreline = dashed\n"
	"dash = 3\n"
	"gap = 9\n"
	"solidonbends = 150\n"
	"solidoncrests = 150\n"
	"edgelines = 1\n"
	"edgeinset = 0.2\n"
	"wear = 0.15\n"
	"junctions = guide\n"
	"layer = Streetlights\n"
	"entity = find:streetlight | find:streetlamp | find:lamppost\n"
	"spacing = 32\n"
	"side = both\n"
	"offset = 0.5\n"
	"facing = mirrored\n"
	"keepapart = 15\n"
	"layer = Patches\n"
	"entity = find:pothole | find:roadpatch | find:asphaltpatch | Basement Collection\\Decals\\Concrete - Patch 1.fpe\n"
	"spacing = 70\n"
	"start = 25\n"
	"side = centre\n"
	"offset = 0\n"
	"facing = random\n"
	"height = 0.01\n"
	"scale = 70, 130\n"
	"jitteralong = 30\n"
	"jitteracross = 2.5\n"
	"followslope = 1\n"
	"layflat = 1\n"
	"\n"
	"[road: Town Street]\n"
	"width = 7\n"
	"shoulder = 1.5\n"
	"smoothing = 40\n"
	"maxgrade = 10\n"
	"crown = 0.1\n"
	"grassmargin = 2.5\n"
	"treemargin = 4\n"
	"texture = asphalt, tarmac, mat23, kind:stone\n"
	"edgetexture = pavement, concrete, cobble, mat18, kind:stone\n"
	"centreline = dashed\n"
	"dash = 2\n"
	"gap = 6\n"
	"wear = 0.25\n"
	"junctions = stop\n"
	"layer = Streetlights\n"
	"entity = find:streetlight | find:streetlamp | find:lamppost\n"
	"spacing = 25\n"
	"side = both\n"
	"offset = 0.3\n"
	"facing = mirrored\n"
	"keepapart = 12\n"
	"\n"
	"[road: Highway]\n"
	"width = 14\n"
	"shoulder = 3\n"
	"smoothing = 150\n"
	"maxgrade = 6\n"
	"crown = 0.15\n"
	"grassmargin = 2\n"
	"treemargin = 5\n"
	"texture = asphalt, tarmac, mat23, kind:stone\n"
	"edgetexture = gravel, mat31, kind:stone\n"
	"centreline = double\n"
	"lanes = 2\n"
	"dash = 3\n"
	"gap = 9\n"
	"edgelines = 1\n"
	"edgeinset = 0.2\n"
	"wear = 0.1\n"
	"junctions = guide\n"
	"layer = Streetlights\n"
	"entity = find:streetlight | find:streetlamp | find:lamppost\n"
	"spacing = 45\n"
	"side = both\n"
	"offset = 1\n"
	"facing = mirrored\n"
	"keepapart = 20\n"
	"\n"
	"[road: Airstrip]\n"
	"width = 30\n"
	"shoulder = 6\n"
	"smoothing = 400\n"
	"maxgrade = 2\n"
	"crown = 0.1\n"
	"grassmargin = 3\n"
	"treemargin = 20\n"
	"texture = asphalt, tarmac, concrete, mat23, kind:stone\n"
	"edgetexture = gravel, mat31, kind:stone\n"
	"\n"
	"[river: Creek]\n"
	"bedwidth = 1.5\n"
	"depth = 0.8\n"
	"banks = 2\n"
	"smoothing = 12\n"
	"grassmargin = 0.5\n"
	"treemargin = 1\n"
	"bedtexture = mat22, kind:stone\n"
	"banktexture = mat10, kind:dirt\n"
	"waterdepth = 0.35\n"
	"bankgrass = Reed\n"
	"bankgrassfrom = -0.3\n"
	"bankgrassto = 1.5\n"
	"bankgrasscover = 0.6\n"
	"rapids = 1\n"
	"steepflow = 1.5\n"
	"bankfoam = 0.2\n"
	"layer = Rocks in Rapids\n"
	"entity = Max Collection\\Rocks\\Rock Small Round.fpe | find:rock\n"
	"spacing = 5\n"
	"side = centre\n"
	"offset = 0\n"
	"facing = random\n"
	"height = -0.1\n"
	"scale = 30, 80\n"
	"jitteralong = 2\n"
	"jitteracross = 0.6\n"
	"onlyinrapids = 0.4\n"
	"layer = Bank Rocks\n"
	"entity = Max Collection\\Rocks\\Rock Small Group.fpe | find:rock\n"
	"spacing = 7\n"
	"side = both\n"
	"offset = 0.2\n"
	"facing = random\n"
	"height = -0.1\n"
	"scale = 40, 90\n"
	"jitteralong = 3\n"
	"jitteracross = 0.5\n"
	"\n"
	"[river: Stream]\n"
	"bedwidth = 4\n"
	"depth = 1.5\n"
	"banks = 3.5\n"
	"smoothing = 25\n"
	"grassmargin = 1\n"
	"treemargin = 2\n"
	"bedtexture = mat22, mat23, kind:stone\n"
	"banktexture = mat10, kind:dirt\n"
	"waterdepth = 0.8\n"
	"bankgrass = Reed\n"
	"bankgrassfrom = -0.5\n"
	"bankgrassto = 2.5\n"
	"bankgrasscover = 0.7\n"
	"rapids = 1\n"
	"steepflow = 1.5\n"
	"bankfoam = 0.25\n"
	"layer = Rocks in Rapids\n"
	"entity = Max Collection\\Rocks\\Rock Small Irregular.fpe | find:rock\n"
	"spacing = 6\n"
	"side = centre\n"
	"offset = 0\n"
	"facing = random\n"
	"height = -0.15\n"
	"scale = 50, 120\n"
	"jitteralong = 3\n"
	"jitteracross = 1.5\n"
	"onlyinrapids = 0.4\n"
	"layer = Bank Rocks\n"
	"entity = Max Collection\\Rocks\\Rock Small Group.fpe | find:rock\n"
	"spacing = 10\n"
	"side = both\n"
	"offset = 0.3\n"
	"facing = random\n"
	"height = -0.15\n"
	"scale = 50, 110\n"
	"jitteralong = 4\n"
	"jitteracross = 0.8\n"
	"\n"
	"[river: River]\n"
	"bedwidth = 15\n"
	"depth = 3\n"
	"banks = 8\n"
	"smoothing = 60\n"
	"grassmargin = 2\n"
	"treemargin = 3\n"
	"bedtexture = mat10, kind:dirt\n"
	"banktexture = mat28, kind:dirt\n"
	"waterdepth = 2.2\n"
	"bankgrass = Reed\n"
	"bankgrassfrom = -0.5\n"
	"bankgrassto = 3\n"
	"bankgrasscover = 0.6\n"
	"rapids = 0.8\n"
	"steepflow = 1.5\n"
	"bankfoam = 0.3\n"
	"layer = Boulders in Rapids\n"
	"entity = Max Collection\\Rocks\\Rock Boulder.fpe | find:boulder | find:rock\n"
	"spacing = 12\n"
	"side = centre\n"
	"offset = 0\n"
	"facing = random\n"
	"height = -0.3\n"
	"scale = 60, 150\n"
	"jitteralong = 5\n"
	"jitteracross = 6\n"
	"onlyinrapids = 0.5\n"
	"\n"
	"[river: Wide River]\n"
	"bedwidth = 40\n"
	"depth = 4.5\n"
	"banks = 15\n"
	"smoothing = 120\n"
	"grassmargin = 3\n"
	"treemargin = 5\n"
	"bedtexture = mat10, kind:dirt\n"
	"banktexture = mat26, kind:sand, kind:dirt\n"
	"waterdepth = 3.2\n"
	"bankgrass = Reed\n"
	"bankgrassfrom = -0.5\n"
	"bankgrassto = 4\n"
	"bankgrasscover = 0.5\n"
	"rapids = 0.5\n"
	"steepflow = 1.2\n"
	"bankfoam = 0.3\n"
	"\n"
	"[river: Irrigation Canal]\n"
	"bedwidth = 2.5\n"
	"depth = 1.2\n"
	"banks = 1.2\n"
	"smoothing = 60\n"
	"grassmargin = 0.5\n"
	"treemargin = 1\n"
	"bedtexture = mat10, kind:dirt\n"
	"banktexture = mat10, kind:dirt\n"
	"waterdepth = 0.8\n"
	"bankgrass = Reed\n"
	"bankgrassfrom = 0\n"
	"bankgrassto = 1\n"
	"bankgrasscover = 0.4\n"
	"rapids = 0\n"
	"steepflow = 0.5\n"
	"bankfoam = 0.05\n";

static const char* g_pSplinePresetFileHeader =
	"; Road presets of your own (Terrain Tools, Roads, Preset). Save as Preset writes this file, and it\n"
	"; can be edited by hand too (comments are not kept). One here with a built-in preset's name replaces it for you.\n"
	"; [road: Name] or [river: Name] starts a preset. Lengths are in metres, grades and scales in percent.\n"
	"; Textures: candidates in order, the first the level's paint palette has: matN (a stock texture, terraintextures\\matN),\n"
	";   kind:dirt (a material type: grass, stone, metal, wood, snow, dirt or sand), any part of a texture's name, or none.\n"
	"; pavement: none, left, right or both, with pavewidth, kerb (its height), kerbradius (at corners), kerboffset (the kerb in\n"
	";   from the road's edge), pavetile (an entity in the entity bank, whose textures pave it) or pavetexture (a colour image\n"
	";   from the Files folder, its _normal and _surface beside it) and tilesize (how far its textures repeat).\n"
	"; layer = <label> starts a layer. Its entity: candidates separated by |, the first installed: a path in the entity bank,\n"
	";   or find:<words> (the first entity file whose name holds the words, spaces, _ and - ignored, your own first).\n"
	"; side: both, left, right, alternate or centre. facing: mirrored (the right side along, the left back), along or random.\n";

static std::string spline_trim( const std::string& text )
{
	const size_t a = text.find_first_not_of( " \t\r\n" );
	if ( a == std::string::npos ) return "";
	const size_t b = text.find_last_not_of( " \t\r\n" );
	return text.substr( a, b - a + 1 );
}

static std::string spline_lower( std::string text )
{
	for ( char& c : text ) c = (char)tolower( (unsigned char)c );
	return text;
}

// lower case without spaces, _ and -, for find:
static std::string spline_squash( const std::string& text )
{
	std::string out;
	for ( char c : text ) if ( c != ' ' && c != '_' && c != '-' ) out += (char)tolower( (unsigned char)c );
	return out;
}

static std::vector<std::string> spline_split( const std::string& text, char separator )
{
	std::vector<std::string> out;
	size_t pos = 0;
	while ( pos <= text.size() )
	{
		size_t end = text.find( separator, pos );
		if ( end == std::string::npos ) end = text.size();
		const std::string item = spline_trim( text.substr( pos, end - pos ) );
		if ( !item.empty() ) out.push_back( item );
		pos = end + 1;
	}
	return out;
}

// the material types the paint palette sets for footsteps (M-TerrainNew's Texture Material Type)
static int spline_kindcode( const std::string& name )
{
	if ( name == "grass" ) return 0;
	if ( name == "stone" ) return 1;
	if ( name == "metal" ) return 2;
	if ( name == "wood" ) return 3;
	if ( name == "snow" ) return 6;
	if ( name == "generic" || name == "tarmac" ) return 10;
	if ( name == "dirt" ) return 11;
	if ( name == "sand" ) return 13;
	return -2;
}

static const char* spline_kindname( int code )
{
	switch ( code )
	{
		case 0: return "grass";
		case 1: return "stone";
		case 2: return "metal";
		case 3: return "wood";
		case 6: return "snow";
		case 11: return "dirt";
		case 13: return "sand";
	}
	return nullptr; // generic (the default of a custom texture), or not known
}

static void spline_parsepresets( const char* pText, bool bUser, std::vector<sSplinePreset>& out )
{
	const float M = SPLINE_UNITS_PER_M;
	const std::string text( pText );
	int preset = -1;
	bool bLayer = false;
	size_t pos = 0;
	while ( pos < text.size() )
	{
		size_t end = text.find( '\n', pos );
		if ( end == std::string::npos ) end = text.size();
		const std::string line = spline_trim( text.substr( pos, end - pos ) );
		pos = end + 1;
		if ( line.empty() || line[0] == ';' || line[0] == '#' ) continue;
		if ( line[0] == '[' )
		{
			preset = -1;
			bLayer = false;
			const size_t close = line.find( ']' );
			const size_t colon = line.find( ':' );
			if ( close == std::string::npos || colon == std::string::npos || colon > close ) continue;
			const std::string kind = spline_lower( spline_trim( line.substr( 1, colon - 1 ) ) );
			sSplinePreset p;
			p.name = spline_trim( line.substr( colon + 1, close - colon - 1 ) ).substr( 0, 63 );
			p.bUser = bUser;
			if ( kind == "road" ) p.kind = SPLINE_KIND_ROAD;
			else if ( kind == "river" ) p.kind = SPLINE_KIND_RIVER;
			else continue;
			if ( p.name.empty() ) continue;
			out.push_back( p );
			preset = (int)out.size() - 1;
			continue;
		}
		if ( preset < 0 ) continue;
		sSplinePreset& p = out[ preset ];
		const size_t eq = line.find( '=' );
		if ( eq == std::string::npos ) continue;
		const std::string key = spline_lower( spline_trim( line.substr( 0, eq ) ) );
		const std::string value = spline_trim( line.substr( eq + 1 ) );
		const float f = (float)atof( value.c_str() );
		const int i = atoi( value.c_str() );
		if ( key == "layer" )
		{
			sSplineLayer layer;
			layer.keepApart = 0.0f; // the struct's default is a road lamp's
			p.layers.push_back( layer );
			p.entities.push_back( "" );
			bLayer = true;
			continue;
		}
		if ( bLayer )
		{
			sSplineLayer& l = p.layers.back();
			const std::string v = spline_lower( value );
			if ( key == "entity" ) p.entities.back() = value;
			else if ( key == "name" ) strcpy_s( l.name, 64, value.substr( 0, 63 ).c_str() );
			else if ( key == "spacing" ) l.spacing = f * M;
			else if ( key == "start" ) l.start = f * M;
			else if ( key == "side" ) l.side = v == "left" ? SPLINE_SIDE_LEFT : v == "right" ? SPLINE_SIDE_RIGHT : v == "alternate" ? SPLINE_SIDE_ALTERNATE : (v == "centre" || v == "center") ? SPLINE_SIDE_CENTRE : SPLINE_SIDE_BOTH;
			else if ( key == "offset" ) l.offset = f * M;
			else if ( key == "facing" ) l.facing = v == "along" ? SPLINE_FACE_ALONG : v == "random" ? SPLINE_FACE_RANDOM : SPLINE_FACE_MIRRORED;
			else if ( key == "turn" ) l.turn = f;
			else if ( key == "height" ) l.height = f * M;
			else if ( key == "scale" )
			{
				float a = 100.0f, b = 100.0f;
				const int n = sscanf_s( value.c_str(), "%f , %f", &a, &b );
				l.scaleMin = a;
				l.scaleMax = n >= 2 ? b : a;
			}
			else if ( key == "jitteralong" ) l.jitter = f * M;
			else if ( key == "jitteracross" ) l.jitterAcross = f * M;
			else if ( key == "keepapart" ) l.keepApart = f * M;
			else if ( key == "followslope" ) l.followSlope = i != 0;
			else if ( key == "layflat" ) l.layFlat = std::min( 2, std::max( 0, i ) );
			else if ( key == "onlyinrapids" ) l.minTurbulence = f;
			else if ( key == "on" ) l.enabled = i != 0;
			continue;
		}
		if ( key == "smoothing" ) { p.road.smoothing = f * M; p.river.smoothing = f * M; }
		else if ( key == "grassmargin" ) { p.road.grassMargin = f * M; p.river.grassMargin = f * M; }
		else if ( key == "treemargin" ) { p.road.treeMargin = f * M; p.river.treeMargin = f * M; }
		else if ( key == "width" ) p.road.width = f * M;
		else if ( key == "shoulder" ) p.road.shoulder = f * M;
		else if ( key == "maxgrade" ) p.road.maxGrade = f;
		else if ( key == "crown" ) p.road.crown = f * M;
		else if ( key == "centreline" || key == "centerline" )
		{
			const std::string v = spline_lower( value );
			p.road.markCentre = v == "dashed" ? SPLINE_MARK_DASHED : v == "solid" ? SPLINE_MARK_SOLID : v == "double" ? SPLINE_MARK_DOUBLE : v == "soliddashed" ? SPLINE_MARK_SOLIDDASHED : SPLINE_MARK_NONE;
		}
		else if ( key == "centrecolour" || key == "centercolor" ) p.road.markCentreYellow = spline_lower( value ) == "yellow";
		else if ( key == "lanes" ) p.road.markLanes = std::min( 4, std::max( 1, i ) );
		else if ( key == "edgelines" ) p.road.markEdges = i != 0;
		else if ( key == "edgecolour" || key == "edgecolor" ) p.road.markEdgeYellow = spline_lower( value ) == "yellow";
		else if ( key == "edgeinset" ) p.road.markEdgeInset = f * M;
		else if ( key == "linewidth" ) p.road.markLineWidth = f * M;
		else if ( key == "edgewidth" ) p.road.markEdgeWidth = f * M;
		else if ( key == "dash" ) p.road.markDash = f * M;
		else if ( key == "gap" ) p.road.markGap = f * M;
		else if ( key == "solidonbends" ) p.road.markBendRadius = f * M;
		else if ( key == "solidoncrests" ) p.road.markCrestSight = f * M;
		else if ( key == "wear" ) p.road.markWear = f;
		else if ( key == "asphaltwear" )
		{
			p.road.wearSame = spline_lower( value ) == "same" ? 1 : 0;
			p.road.wearAsphalt = p.road.wearSame ? 0.0f : std::min( 1.0f, std::max( 0.0f, f ) );
		}
		else if ( key == "junctions" )
		{
			const std::string v = spline_lower( value );
			p.road.markJunctions = v == "stop" ? SPLINE_MARKJUNCTION_STOP : v == "guide" ? SPLINE_MARKJUNCTION_GUIDE : SPLINE_MARKJUNCTION_CONTINUE;
		}
		else if ( key == "pavement" )
		{
			const std::string v = spline_lower( value );
			p.road.paveSides = v == "left" ? SPLINE_PAVE_LEFT : v == "right" ? SPLINE_PAVE_RIGHT : v == "both" ? SPLINE_PAVE_LEFT | SPLINE_PAVE_RIGHT : 0;
		}
		else if ( key == "pavewidth" ) p.road.paveWidth = f * M;
		else if ( key == "kerb" ) p.road.paveKerb = f * M;
		else if ( key == "kerbradius" ) p.road.paveRadius = f * M;
		else if ( key == "pavetile" )
		{
			memset( p.road.paveTile, 0, sizeof(p.road.paveTile) );
			strcpy_s( p.road.paveTile, 260, value.c_str() );
		}
		else if ( key == "tilesize" ) p.road.paveTileSize = f * M;
		else if ( key == "kerboffset" ) p.road.paveInset = f * M;
		else if ( key == "pavingwear" ) p.road.wearPave = std::min( 1.0f, std::max( 0.0f, f ) );
		else if ( key == "pavingmoss" ) p.road.mossPave = std::min( 1.0f, std::max( 0.0f, f ) );
		else if ( key == "pavingrelief" ) p.road.reliefPave = std::min( 3.0f, std::max( 0.0f, f ) );
		else if ( key == "kerbstones" )
		{
			memset( p.road.kerbKind, 0, sizeof(p.road.kerbKind) );
			strncpy_s( p.road.kerbKind, 64, value.c_str(), 63 );
		}
		else if ( key == "kerbstonewidth" ) p.road.kerbStoneWidth = std::max( 0.0f, f * M );
		else if ( key == "pavetexture" )
		{
			memset( p.road.paveColour, 0, sizeof(p.road.paveColour) );
			strcpy_s( p.road.paveColour, 260, value.c_str() );
		}
		else if ( key == "texture" || key == "bedtexture" ) p.textures[0] = value;
		else if ( key == "edgetexture" || key == "banktexture" ) p.textures[1] = value;
		else if ( key == "bedwidth" ) p.river.bedWidth = f * M;
		else if ( key == "depth" ) p.river.depth = f * M;
		else if ( key == "banks" ) p.river.banks = f * M;
		else if ( key == "downhill" ) p.river.downhill = i != 0;
		else if ( key == "waterdepth" ) p.river.waterDepth = f * M;
		else if ( key == "wadedepth" ) p.river.wadeDepth = f * M;
		else if ( key == "bankgrass" )
		{
			p.river.plantGrass = 0;
			for ( uint32_t g = 0; g < GGGrass::GGGrass_GetNumSelectableTypes(); g++ )
			{
				if ( _stricmp( value.c_str(), GGGrass::GGGrass_GetTextureShortName( 0, g ) ) == 0 ) { p.river.plantGrass = (int)g + 1; break; }
			}
		}
		else if ( key == "bankgrassfrom" ) p.river.plantGrassFrom = f * M;
		else if ( key == "bankgrassto" ) p.river.plantGrassTo = f * M;
		else if ( key == "bankgrasscover" ) p.river.plantGrassCover = f;
		else if ( key == "banktreespacing" ) p.river.plantTreeSpacing = f * M;
		else if ( key == "banktreesfrom" ) p.river.plantTreeFrom = f * M;
		else if ( key == "banktreesto" ) p.river.plantTreeTo = f * M;
		else if ( key == "rapids" ) p.river.rapids = f;
		else if ( key == "steepflow" ) p.river.steepFlow = f;
		else if ( key == "bankfoam" ) p.river.foam = f;
		else if ( key == "raisebanks" ) p.river.raiseBanks = i != 0;
		else if ( key == "calmend" ) p.river.calmEnd = i != 0;
		else if ( key == "mainlook" ) p.river.mainLook = i != 0;
		else if ( key == "colour" || key == "color" ) sscanf_s( value.c_str(), "%f , %f , %f", &p.river.colour[0], &p.river.colour[1], &p.river.colour[2] );
		else if ( key == "clarity" ) p.river.clarity = f;
		else if ( key == "seedepth" ) p.river.seeDepth = f * M;
		else if ( key == "flow" ) p.river.flow = f;
		else if ( key == "waves" ) p.river.waves = f;
		else if ( key == "ripples" ) p.river.ripples = f;
	}
}

// the built-in presets, and the user's (in place of a built-in one of the same name)
static void spline_loadpresets( void )
{
	g_bSplinePresetsLoaded = true;
	g_SplineBuiltInPresets.clear();
	g_SplineUserPresets.clear();
	spline_parsepresets( g_pSplineBuiltInPresets, false, g_SplineBuiltInPresets );
	char pPath[ MAX_PATH ] = SPLINE_PRESET_FILE;
	GG_GetRealPath( pPath, 0 );
	FILE* fp = nullptr;
	if ( fopen_s( &fp, pPath, "rb" ) == 0 && fp )
	{
		std::string text;
		char buffer[ 4096 ];
		size_t got = 0;
		while ( (got = fread( buffer, 1, sizeof(buffer), fp )) > 0 ) text.append( buffer, got );
		fclose( fp );
		spline_parsepresets( text.c_str(), true, g_SplineUserPresets );
	}
	g_SplinePresets = g_SplineBuiltInPresets;
	for ( const sSplinePreset& user : g_SplineUserPresets )
	{
		bool bReplaced = false;
		for ( sSplinePreset& p : g_SplinePresets )
		{
			if ( p.kind != user.kind || _stricmp( p.name.c_str(), user.name.c_str() ) != 0 ) continue;
			p = user;
			bReplaced = true;
			break;
		}
		if ( !bReplaced ) g_SplinePresets.push_back( user );
	}
}

// the material slot a palette entry paints (the palette's order can differ from the slots')
static int spline_paletteslot( int iL )
{
	return sTerrainTexturesID[ 0 ] > 0 ? sTerrainSelectionID[ iL ] : iL;
}

// the stock texture (terraintextures\matN) a palette entry shows, or the one a custom texture folder's entry says it
// copies with a "matN" word in its path (15_mat15_Canyon Gravel Path\Color.dds); -1 another
static int spline_entrymat( int iL )
{
	const std::string path = spline_lower( t.visuals.sTerrainTextures[ iL ].Get() );
	const char* pMat = "terraintextures\\mat";
	const size_t at = path.find( pMat );
	if ( at != std::string::npos ) return atoi( path.c_str() + at + strlen( pMat ) );
	for ( size_t k = path.find( "mat" ); k != std::string::npos; k = path.find( "mat", k + 1 ) )
	{
		const bool bWordStart = k == 0 || path[ k - 1 ] == '\\' || path[ k - 1 ] == '/' || path[ k - 1 ] == '_' || path[ k - 1 ] == ' ' || path[ k - 1 ] == '-';
		if ( !bWordStart || k + 3 >= path.size() || !isdigit( (unsigned char)path[ k + 3 ] ) ) continue;
		size_t e = k + 3;
		while ( e < path.size() && isdigit( (unsigned char)path[ e ] ) ) e++;
		if ( e < path.size() && isalpha( (unsigned char)path[ e ] ) ) continue;
		return atoi( path.c_str() + k + 3 );
	}
	return -1;
}

// a palette entry's material type: a stock texture's from terraintextures\matsounds.txt, a custom one's as set in the
// palette; -1 not known
static int spline_entrykind( int iL )
{
	extern int g_iCustomTerrainMatSounds[32];
	if ( t.visuals.customTexturesFolder.Len() > 0 ) return g_iCustomTerrainMatSounds[ iL ];
	static int kinds[ 100 ];
	static bool bRead = false;
	if ( !bRead )
	{
		bRead = true;
		for ( int& k : kinds ) k = -1;
		char pPath[ MAX_PATH ] = "terraintextures\\matsounds.txt";
		GG_GetRealPath( pPath, 0 );
		FILE* fp = nullptr;
		if ( fopen_s( &fp, pPath, "r" ) == 0 && fp )
		{
			char line[ 128 ];
			int mat = 0, kind = 0;
			while ( fgets( line, 128, fp ) ) if ( sscanf_s( line, "mat%d=%d", &mat, &kind ) == 2 && mat >= 0 && mat < 100 ) kinds[ mat ] = kind;
			fclose( fp );
		}
	}
	const int mat = spline_entrymat( iL );
	return mat >= 0 && mat < 100 ? kinds[ mat ] : -1;
}

// texture candidates to a material slot + 1 (0 paints nothing): the first the palette has
static int spline_presettexture( const std::string& candidates )
{
	for ( const std::string& candidate : spline_split( candidates, ',' ) )
	{
		const std::string c = spline_lower( candidate );
		if ( c == "none" ) return 0;
		bool bMat = c.size() > 3 && c.compare( 0, 3, "mat" ) == 0;
		for ( size_t k = 3; bMat && k < c.size(); k++ ) if ( !isdigit( (unsigned char)c[k] ) ) bMat = false;
		for ( int iL = 0; iL < 32; iL++ )
		{
			if ( t.visuals.sTerrainTextures[ iL ].Len() == 0 ) continue;
			bool bMatch = false;
			if ( c.compare( 0, 5, "kind:" ) == 0 ) bMatch = spline_entrykind( iL ) == spline_kindcode( c.substr( 5 ) );
			else if ( bMat ) bMatch = spline_entrymat( iL ) == atoi( c.c_str() + 3 );
			else bMatch = spline_lower( t.visuals.sTerrainTexturesName[ iL ].Get() ).find( c ) != std::string::npos || spline_lower( t.visuals.sTerrainTextures[ iL ].Get() ).find( c ) != std::string::npos;
			if ( bMatch ) return spline_paletteslot( iL ) + 1;
		}
	}
	return 0;
}

// a material slot as texture candidates: its stock texture, its name if the user gave it one, its material type
static std::string spline_texturecandidates( int material )
{
	if ( material <= 0 ) return "none";
	for ( int iL = 0; iL < 32; iL++ )
	{
		if ( t.visuals.sTerrainTextures[ iL ].Len() == 0 || spline_paletteslot( iL ) != material - 1 ) continue;
		std::vector<std::string> out;
		const int mat = spline_entrymat( iL );
		if ( mat > 0 ) out.push_back( "mat" + std::to_string( mat ) );
		std::string name = t.visuals.sTerrainTexturesName[ iL ].Get();
		name.erase( std::remove( name.begin(), name.end(), ',' ), name.end() );
		bool bDefaultName = name.compare( 0, 9, "Material " ) == 0;
		for ( size_t k = 9; bDefaultName && k < name.size(); k++ ) if ( !isdigit( (unsigned char)name[k] ) ) bDefaultName = false;
		if ( !name.empty() && !bDefaultName ) out.push_back( name );
		const char* pKind = spline_kindname( spline_entrykind( iL ) );
		if ( pKind ) out.push_back( std::string( "kind:" ) + pKind );
		std::string text;
		for ( const std::string& item : out ) text += (text.empty() ? "" : ", ") + item;
		return text.empty() ? "none" : text;
	}
	return "none";
}

// every entity file in the entity banks (relative to the bank), the user's own first
static void spline_scanentities( const std::string& root, const std::string& rel, std::vector<std::string>& out )
{
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA( (root + "\\" + rel + "*").c_str(), &fd );
	if ( h == INVALID_HANDLE_VALUE ) return;
	do
	{
		if ( fd.cFileName[0] == '.' ) continue;
		if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
		{
			if ( _stricmp( fd.cFileName, "_markers" ) != 0 ) spline_scanentities( root, rel + fd.cFileName + "\\", out );
			continue;
		}
		const size_t len = strlen( fd.cFileName );
		if ( len > 4 && _stricmp( fd.cFileName + len - 4, ".fpe" ) == 0 ) out.push_back( rel + fd.cFileName );
	}
	while ( FindNextFileA( h, &fd ) );
	FindClose( h );
}

static void spline_entitylist( std::vector<std::string>& out )
{
	out.clear();
	char pInstall[ MAX_PATH ];
	GetCurrentDirectoryA( MAX_PATH, pInstall );
	strcat_s( pInstall, MAX_PATH, "\\entitybank" );
	char pWrite[ MAX_PATH ] = "entitybank";
	GG_GetRealPath( pWrite, 0 );
	std::vector<std::string> mine, theirs;
	if ( _stricmp( pWrite, pInstall ) != 0 ) spline_scanentities( pWrite, "", mine );
	spline_scanentities( pInstall, "", theirs );
	// the user's own folder first
	for ( int pass = 0; pass < 2; pass++ )
	{
		for ( const std::string& file : mine ) if ( (_strnicmp( file.c_str(), "user\\", 5 ) == 0) == (pass == 0) ) out.push_back( file );
	}
	for ( const std::string& file : theirs ) if ( std::find( out.begin(), out.end(), file ) == out.end() ) out.push_back( file );
}

// entity candidates to an entity (relative to the bank), "" none installed
static std::string spline_presetentity( const std::string& candidates, std::vector<std::string>& files, bool* pScanned )
{
	for ( const std::string& candidate : spline_split( candidates, '|' ) )
	{
		if ( _strnicmp( candidate.c_str(), "find:", 5 ) == 0 )
		{
			const std::string words = spline_squash( candidate.substr( 5 ) );
			if ( words.empty() ) continue;
			if ( !*pScanned ) { spline_entitylist( files ); *pScanned = true; }
			for ( const std::string& file : files )
			{
				const size_t slash = file.find_last_of( '\\' );
				std::string name = slash == std::string::npos ? file : file.substr( slash + 1 );
				if ( name.size() > 4 ) name.resize( name.size() - 4 );
				if ( spline_squash( name ).find( words ) != std::string::npos ) return file;
			}
			continue;
		}
		char pPath[ MAX_PATH ];
		sprintf_s( pPath, MAX_PATH, "entitybank\\%s", candidate.c_str() );
		GG_GetRealPath( pPath, 0 );
		if ( FileExist( pPath ) ) return candidate;
	}
	return "";
}

// what a preset sets: Edited shows once these differ from when it was set
// (roadBytes, riverBytes and layerBytes: the settings as an older version had them, the fields added since left out)
static uint64_t spline_presetsignature( const sSpline& s, size_t riverBytes = sizeof(sSplineRiver), size_t layerBytes = sizeof(sSplineLayer), size_t roadBytes = sizeof(sSplineRoad) )
{
	uint64_t h = 0xcbf29ce484222325ULL;
	h = spline_hashmix( h, &s.kind, sizeof(s.kind) );
	sSplineRoad r = s.road;
	r.autoApply = 0;
	sSplineRiver v = s.river;
	v.autoApply = 0;
	if ( s.kind == SPLINE_KIND_ROAD ) h = spline_hashmix( h, &r, roadBytes );
	if ( s.kind == SPLINE_KIND_RIVER ) h = spline_hashmix( h, &v, riverBytes );
	for ( const sSplineLayer& layer : s.layers ) if ( !layer.frozen ) h = spline_hashmix( h, &layer, layerBytes );
	return h ? h : 1;
}

// sets a spline from a preset: its settings and textures, and its layers in place of those it had (a frozen layer stays,
// with its entities); Update as I Edit stays as it was
static void spline_applypreset( sSpline& s, const sSplinePreset& p )
{
	spline_unplace( s );
	s.placedSignature = 0; // placed again, though the layers and bake may come out as they were
	s.kind = p.kind;
	const int textures[2] = { spline_presettexture( p.textures[0] ), spline_presettexture( p.textures[1] ) };
	if ( p.kind == SPLINE_KIND_ROAD )
	{
		const int autoApply = s.road.autoApply;
		s.road = p.road;
		s.road.autoApply = autoApply;
		s.road.material = textures[0];
		s.road.edgeMaterial = textures[1];
		// its pavements' textures from their tile here (a preset names only the tile)
		spline_pavetextures( s.road, false );
	}
	else
	{
		const int autoApply = s.river.autoApply;
		s.river = p.river;
		s.river.autoApply = autoApply;
		s.river.bedMaterial = textures[0];
		s.river.bankMaterial = textures[1];
	}
	std::vector<sSplineLayer> layers;
	std::vector<int> moved( s.layers.size(), -1 );
	for ( int li = 0; li < (int)s.layers.size(); li++ )
	{
		if ( !s.layers[ li ].frozen ) continue;
		moved[ li ] = (int)layers.size();
		layers.push_back( s.layers[ li ] );
	}
	spline_retag( s, moved ); // the frozen layers' entities, records and empty slots follow them
	std::vector<std::string> files;
	bool bScanned = false;
	for ( size_t li = 0; li < p.layers.size(); li++ )
	{
		sSplineLayer layer = p.layers[ li ];
		strcpy_s( layer.entity, 260, spline_presetentity( p.entities[ li ], files, &bScanned ).c_str() );
		layers.push_back( layer );
	}
	s.layers.swap( layers );
	strcpy_s( s.preset, 64, p.name.c_str() );
	s.presetSignature = spline_presetsignature( s );
}

static std::string spline_number( float value )
{
	char text[ 32 ];
	sprintf_s( text, 32, "%.3f", value );
	char* pEnd = text + strlen( text ) - 1;
	while ( pEnd > text && *pEnd == '0' ) *pEnd-- = 0;
	if ( *pEnd == '.' ) *pEnd = 0;
	return text;
}

static void spline_writepreset( std::string& out, const sSplinePreset& p )
{
	const float M = SPLINE_UNITS_PER_M;
	auto line = [&out]( const char* pKey, const std::string& value ) { out += pKey; out += " = "; out += value; out += "\n"; };
	auto metres = [&]( const char* pKey, float units ) { line( pKey, spline_number( units / M ) ); };
	auto number = [&]( const char* pKey, float value ) { line( pKey, spline_number( value ) ); };
	out += std::string( "[" ) + (p.kind == SPLINE_KIND_RIVER ? "river" : "road") + ": " + p.name + "]\n";
	if ( p.kind == SPLINE_KIND_ROAD )
	{
		const sSplineRoad& r = p.road;
		metres( "width", r.width );
		metres( "shoulder", r.shoulder );
		metres( "smoothing", r.smoothing );
		number( "maxgrade", r.maxGrade );
		metres( "crown", r.crown );
		metres( "grassmargin", r.grassMargin );
		metres( "treemargin", r.treeMargin );
		line( "texture", p.textures[0] );
		line( "edgetexture", p.textures[1] );
		const char* centres[] = { "none", "dashed", "solid", "double", "soliddashed" };
		line( "centreline", centres[ std::min( 4, std::max( 0, r.markCentre ) ) ] );
		if ( r.markCentre != SPLINE_MARK_NONE ) line( "centrecolour", r.markCentreYellow ? "yellow" : "white" );
		number( "lanes", (float)r.markLanes );
		number( "edgelines", (float)r.markEdges );
		if ( r.markEdges )
		{
			line( "edgecolour", r.markEdgeYellow ? "yellow" : "white" );
			metres( "edgeinset", r.markEdgeInset );
			metres( "edgewidth", r.markEdgeWidth );
		}
		metres( "linewidth", r.markLineWidth );
		metres( "dash", r.markDash );
		metres( "gap", r.markGap );
		metres( "solidonbends", r.markBendRadius );
		metres( "solidoncrests", r.markCrestSight );
		number( "wear", r.markWear );
		if ( r.wearSame ) line( "asphaltwear", "same" );
		else number( "asphaltwear", r.wearAsphalt );
		const char* junctions[] = { "continue", "stop", "guide" };
		line( "junctions", junctions[ std::min( 2, std::max( 0, r.markJunctions ) ) ] );
		if ( r.paveSides )
		{
			const char* sides[] = { "none", "left", "right", "both" };
			line( "pavement", sides[ std::min( 3, std::max( 0, r.paveSides ) ) ] );
			metres( "pavewidth", r.paveWidth );
			metres( "kerb", r.paveKerb );
			metres( "kerbradius", r.paveRadius );
			metres( "kerboffset", r.paveInset );
			if ( r.paveTile[0] || !r.paveColour[0] ) line( "pavetile", r.paveTile );
			else line( "pavetexture", r.paveColour );
			metres( "tilesize", r.paveTileSize );
			number( "pavingwear", r.wearPave );
			number( "pavingmoss", r.mossPave );
			number( "pavingrelief", r.reliefPave );
			if ( r.kerbKind[0] ) line( "kerbstones", r.kerbKind );
			if ( r.kerbStoneWidth > 0 ) metres( "kerbstonewidth", r.kerbStoneWidth );
		}
	}
	else
	{
		const sSplineRiver& v = p.river;
		metres( "bedwidth", v.bedWidth );
		metres( "depth", v.depth );
		metres( "banks", v.banks );
		metres( "smoothing", v.smoothing );
		metres( "grassmargin", v.grassMargin );
		metres( "treemargin", v.treeMargin );
		line( "bedtexture", p.textures[0] );
		line( "banktexture", p.textures[1] );
		number( "downhill", (float)v.downhill );
		metres( "waterdepth", v.waterDepth );
		metres( "wadedepth", v.wadeDepth );
		line( "bankgrass", v.plantGrass > 0 ? GGGrass::GGGrass_GetTextureShortName( 0, (uint32_t)(v.plantGrass - 1) ) : "none" );
		if ( v.plantGrass > 0 )
		{
			metres( "bankgrassfrom", v.plantGrassFrom );
			metres( "bankgrassto", v.plantGrassTo );
			number( "bankgrasscover", v.plantGrassCover );
		}
		metres( "banktreespacing", v.plantTreeSpacing );
		metres( "banktreesfrom", v.plantTreeFrom );
		metres( "banktreesto", v.plantTreeTo );
		number( "rapids", v.rapids );
		number( "steepflow", v.steepFlow );
		number( "bankfoam", v.foam );
		number( "raisebanks", (float)v.raiseBanks );
		number( "calmend", (float)v.calmEnd );
		number( "mainlook", (float)v.mainLook );
		if ( !v.mainLook )
		{
			line( "colour", spline_number( v.colour[0] ) + ", " + spline_number( v.colour[1] ) + ", " + spline_number( v.colour[2] ) );
			number( "clarity", v.clarity );
			metres( "seedepth", v.seeDepth );
			number( "flow", v.flow );
			number( "waves", v.waves );
			number( "ripples", v.ripples );
		}
	}
	const char* sides[] = { "both", "left", "right", "alternate", "centre" };
	const char* faces[] = { "mirrored", "along", "random" };
	for ( size_t li = 0; li < p.layers.size(); li++ )
	{
		const sSplineLayer& l = p.layers[ li ];
		const char* pName = strrchr( l.entity, '\\' );
		line( "layer", pName ? pName + 1 : (l.entity[0] ? l.entity : "Layer") );
		line( "entity", p.entities[ li ] );
		if ( l.name[0] ) line( "name", l.name );
		metres( "spacing", l.spacing );
		metres( "start", l.start );
		line( "side", sides[ std::min( 4, std::max( 0, l.side ) ) ] );
		metres( "offset", l.offset );
		line( "facing", faces[ std::min( 2, std::max( 0, l.facing ) ) ] );
		number( "turn", l.turn );
		metres( "height", l.height );
		line( "scale", spline_number( l.scaleMin ) + ", " + spline_number( l.scaleMax ) );
		metres( "jitteralong", l.jitter );
		metres( "jitteracross", l.jitterAcross );
		metres( "keepapart", l.keepApart );
		number( "followslope", (float)l.followSlope );
		number( "layflat", (float)l.layFlat );
		if ( p.kind == SPLINE_KIND_RIVER ) number( "onlyinrapids", l.minTurbulence );
		number( "on", (float)l.enabled );
	}
	out += "\n";
}

static bool spline_savepresetfile( void )
{
	std::string out = g_pSplinePresetFileHeader;
	out += "\n";
	for ( const sSplinePreset& p : g_SplineUserPresets ) spline_writepreset( out, p );
	char pPath[ MAX_PATH ] = SPLINE_PRESET_FILE;
	GG_GetRealPath( pPath, 1 );
	FILE* fp = nullptr;
	if ( fopen_s( &fp, pPath, "wb" ) != 0 || !fp ) return false;
	fwrite( out.data(), 1, out.size(), fp );
	fclose( fp );
	return true;
}

static int spline_findpreset( const std::vector<sSplinePreset>& presets, int kind, const char* pName )
{
	for ( int pi = 0; pi < (int)presets.size(); pi++ ) if ( presets[ pi ].kind == kind && _stricmp( presets[ pi ].name.c_str(), pName ) == 0 ) return pi;
	return -1;
}

// the spline's settings, textures and layers as the user's own preset (one of the same name replaced)
static bool spline_saveaspreset( sSpline& s, const char* pName )
{
	sSplinePreset p;
	p.name = pName;
	p.kind = s.kind;
	p.bUser = true;
	p.road = s.road;
	p.river = s.river;
	p.road.autoApply = p.river.autoApply = 1;
	if ( s.kind == SPLINE_KIND_ROAD )
	{
		p.textures[0] = spline_texturecandidates( s.road.material );
		p.textures[1] = spline_texturecandidates( s.road.edgeMaterial );
	}
	else
	{
		p.textures[0] = spline_texturecandidates( s.river.bedMaterial );
		p.textures[1] = spline_texturecandidates( s.river.bankMaterial );
	}
	for ( const sSplineLayer& layer : s.layers )
	{
		sSplineLayer l = layer;
		l.frozen = 0;
		p.layers.push_back( l );
		p.entities.push_back( layer.entity );
	}
	const int at = spline_findpreset( g_SplineUserPresets, p.kind, pName );
	if ( at >= 0 ) g_SplineUserPresets[ at ] = p;
	else g_SplineUserPresets.push_back( p );
	const bool bSaved = spline_savepresetfile();
	spline_loadpresets();
	strcpy_s( s.preset, 64, pName );
	s.presetSignature = spline_presetsignature( s );
	return bSaved;
}

// the level's other splines set from the preset of this name (of the spline's kind), and how many of them were edited since
static int spline_presetusers( const sSpline& s, const char* pName, int* pEdited )
{
	int users = 0;
	*pEdited = 0;
	for ( const sSpline& other : g_Splines )
	{
		if ( &other == &s || other.kind != s.kind || _stricmp( other.preset, pName ) != 0 ) continue;
		users++;
		if ( spline_presetsignature( other ) != other.presetSignature ) (*pEdited)++;
	}
	return users;
}

// after Save as Preset, the level's other splines set from the preset of that name are set from it again (their nodes
// and frozen layers stay); those edited since too unless left. They bake and place again by themselves, and the change
// is one undo step with the save's
static int spline_updatepresetusers( const sSpline& s, const char* pName, bool bEdited )
{
	const int at = spline_findpreset( g_SplinePresets, s.kind, pName );
	if ( at < 0 ) return 0;
	const sSplinePreset p = g_SplinePresets[ at ];
	int updated = 0;
	for ( sSpline& other : g_Splines )
	{
		if ( &other == &s || other.kind != s.kind || _stricmp( other.preset, pName ) != 0 ) continue;
		if ( !bEdited && spline_presetsignature( other ) != other.presetSignature ) continue;
		spline_applypreset( other, p );
		updated++;
	}
	return updated;
}

// a pavement's or a fill's own tile: its entity's textures, picked from the object library or a file, or a texture of its
// own (its colour image, the normal and surface beside it by name), and how far they repeat; true when changed
static bool spline_rowtile( sSplineRoad& r, bool bFill )
{
	char* pTile = bFill ? r.fillTile : r.paveTile;
	char* pColour = bFill ? r.fillColour : r.paveColour;
	const char* pNormal = bFill ? r.fillNormal : r.paveNormal;
	float* pSize = bFill ? &r.fillTileSize : &r.paveTileSize;
	const char* pId = bFill ? "fill" : "pave";
	char id[ 64 ];
	bool bChanged = false;
	spline_row( "Tile" );
	sprintf_s( id, 64, "##spline%stile", pId );
	bool bTile = ImGui::InputText( id, pTile, 260, ImGuiInputTextFlags_EnterReturnsTrue );
	sprintf_s( id, 64, "##spline%slibrarypick", pId );
	const ImGuiID pickID = ImGui::GetID( id );
	if ( iSelectedLibraryStingReturnID == (int)pickID )
	{
		memset( pTile, 0, 260 );
		strcpy_s( pTile, 260, sSelectedLibrarySting.Get() );
		iSelectedLibraryStingReturnID = -1;
		sSelectedLibrarySting = "";
		g_bLibraryPickEntity = false;
		bTile = true;
	}
	ImGui::SetCursorPosX( fRowFieldX );
	const float half = (fRowRight - fRowFieldX) * 0.5f - 2.0f;
	sprintf_s( id, 64, "Library...##spline%slibrary", pId );
	if ( ImGui::StyleButton( id, ImVec2( half, 0 ) ) )
	{
		bExternal_Entities_Window = true;
		iDisplayLibraryType = 0;
		iDisplayLibrarySubType = 0;
		iLibraryStingReturnToID = (int)pickID;
		g_bLibraryPickEntity = true;
	}
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Pick the tile in the object library: its textures pave it, its size is the Tile Size" );
	ImGui::SameLine();
	sprintf_s( id, 64, "File...##spline%schoose", pId );
	if ( ImGui::StyleButton( id, ImVec2( half, 0 ) ) )
	{
		char pStart[ MAX_PATH ] = "entitybank\\";
		GG_GetRealPath( pStart, 0 );
		char pFull[ MAX_PATH ];
		if ( !_fullpath( pFull, pStart, MAX_PATH ) ) strcpy_s( pFull, MAX_PATH, pStart );
		cstr tOldDir = GetDir();
		const char* pChosen = noc_file_dialog_open( NOC_FILE_DIALOG_OPEN, "Entity\0*.fpe\0", pFull, NULL, true, "Choose a Tile" );
		SetDir( tOldDir.Get() );
		if ( pChosen )
		{
			char pLower[ MAX_PATH ];
			strcpy_s( pLower, MAX_PATH, pChosen );
			_strlwr_s( pLower, MAX_PATH );
			const char* pBank = strstr( pLower, "entitybank\\" );
			if ( pBank )
			{
				memset( pTile, 0, 260 );
				strcpy_s( pTile, 260, pChosen + (pBank - pLower) + strlen( "entitybank\\" ) );
				bTile = true;
			}
		}
	}
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Choose the tile's entity file (.fpe) in the entity bank" );
	// or a texture of its own: its colour image, the normal and surface beside it by name
	ImGui::SetCursorPosX( fRowFieldX );
	sprintf_s( id, 64, "Texture...##spline%stexture", pId );
	if ( ImGui::StyleButton( id, ImVec2( fRowRight - fRowFieldX, 0 ) ) )
	{
		char pStart[ MAX_PATH ] = "imagebank\\";
		GG_GetRealPath( pStart, 0 );
		char pFull[ MAX_PATH ];
		if ( !_fullpath( pFull, pStart, MAX_PATH ) ) strcpy_s( pFull, MAX_PATH, pStart );
		cstr tOldDir = GetDir();
		const char* pChosen = noc_file_dialog_open( NOC_FILE_DIALOG_OPEN, "Image\0*.dds;*.png;*.jpg;*.tga;*.bmp\0", pFull, NULL, true, "Choose a Pavement Texture (its colour)" );
		SetDir( tOldDir.Get() );
		if ( pChosen )
		{
			// named from the Files folder (the install's or the writable one), as an entity's textures are
			char pLower[ MAX_PATH ];
			strcpy_s( pLower, MAX_PATH, pChosen );
			_strlwr_s( pLower, MAX_PATH );
			const char* pFiles = strstr( pLower, "\\files\\" );
			g_bPaveTextureOutside = pFiles == nullptr;
			if ( pFiles )
			{
				memset( pTile, 0, 260 );
				memset( pColour, 0, 260 );
				strcpy_s( pColour, 260, pChosen + (pFiles - pLower) + strlen( "\\files\\" ) );
				if ( bFill ) spline_filltextures( r, false ); else spline_pavetextures( r, false );
				bChanged = true;
			}
		}
	}
	// one picked outside a Files folder isn't used (a game finds its files from there)
	if ( g_bPaveTextureOutside )
	{
		ImGui::SetCursorPosX( fRowFieldX );
		ImGui::PushTextWrapPos( fRowRight );
		ImGui::TextColored( ImVec4( 1.0f, 0.6f, 0.2f, 1.0f ), "%s", "That image isn't in a Files folder: copy it (and its _normal and _surface) into Files\\texturebank or Files\\imagebank first." );
		ImGui::PopTextWrapPos();
	}
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Pave it with a texture of your own, not a tile entity: choose its colour image (in a Files folder);\nits normal and surface are found beside it by name (_normal, _surface). Set the Tile Size to how far it repeats." );
	if ( bTile )
	{
		if ( bFill ) spline_filltextures( r, true ); else spline_pavetextures( r, true );
		bChanged = true;
	}
	const char* pFound = strrchr( pColour, '\\' );
	ImGui::SetCursorPosX( fRowFieldX );
	if ( pColour[0] ) ImGui::TextDisabled( "%s%s", pFound ? pFound + 1 : pColour, pNormal[0] ? " (and its normal)" : "" );
	else ImGui::TextDisabled( "%s", pTile[0] ? "No textures found on the tile" : bFill ? "No tile or texture: the roads' paving" : "No tile or texture: plain grey" );
	sprintf_s( id, 64, "##spline%stilesize", pId );
	bChanged |= spline_rowmetres( "Tile Size", id, pSize, 0.1f, 4.0f, "%.2f m" );
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", bFill ? "Its tile's textures repeat this far (set from the tile's size when picked)" : "The tile's textures repeat this far, along the kerb and out from it (set from the tile's size when picked)" );
	return bChanged;
}

// how worn and mossy a paving is (a road's pavements, or a fill's own), and the same given to every road and fill; true when
// changed
static bool spline_rowpavewear( sSplineRoad& r, bool bFill )
{
	bool bChanged = false;
	ImGui::PushID( bFill ? "fillpavingwear" : "pavingwear" );
	spline_row( "Paving Wear" );
	bChanged |= ImGui::SliderFloat( "##splinepavingwear", &r.wearPave, 0.0f, 1.0f, "%.2f" );
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Shown by the DX12 build. 0 the texture laid over and over, as it is. Higher: every stone its own (the repeat goes), stained, cracked and chipped,\nin patches that differ from one part of the town to the next" );
	spline_row( "Paving Moss" );
	bChanged |= ImGui::SliderFloat( "##splinepavingmoss", &r.mossPave, 0.0f, 1.0f, "%.2f" );
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Shown by the DX12 build. Moss in the joints, in patches" );
	spline_row( "Paving Relief" );
	bChanged |= ImGui::SliderFloat( "##splinepavingrelief", &r.reliefPave, 0.0f, 3.0f, "%.2f" );
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Shown by the DX12 build. How far its stones stand up: 0 flat, 1 as its normal map has them" );
	ImGui::SetCursorPosX( fRowFieldX );
	if ( ImGui::Button( "Use on All Paving##splinepavingall" ) )
	{
		for ( sSpline& other : g_Splines )
		{
			if ( other.kind != SPLINE_KIND_ROAD && other.kind != SPLINE_KIND_FILL ) continue;
			other.road.wearPave = r.wearPave;
			other.road.mossPave = r.mossPave;
			other.road.reliefPave = r.reliefPave;
		}
		bChanged = true;
	}
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Every road's pavements and every fill in the level as worn and mossy as this (Undo puts them back)" );
	ImGui::PopID();
	return bChanged;
}

// a fill's own paving (a Fill Block's, or a Paved Area's inside): what it covers, its tile, and the grid its block's
// pavements and fill are tiled on as one; true when changed
static bool spline_rowfillpaving( sSpline& s, int si )
{
	sSplineRoad& r = s.road;
	bool bChanged = false;
	const char* modes[] = { "The Roads'", "Fill Only", "Whole Block" };
	spline_row( "Paving" );
	bChanged |= ImGui::Combo( "##splinefillmode", &r.fillMode, modes, 3 );
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The Roads': each road's pavement carried on over it, as far as the next road's.\nFill Only: its own tile past the pavements, which keep theirs.\nWhole Block: its own tile over the pavements round it too, kerb to kerb." );
	if ( r.fillMode != SPLINE_FILLMODE_ROADS )
	{
		bChanged |= spline_rowtile( r, true );
		if ( s.kind == SPLINE_KIND_FILL ) bChanged |= spline_rowpavewear( r, true );
	}
	const char* grids[] = { "Longest Side", "Square to World", "Angle" };
	spline_row( "Grid" );
	bChanged |= ImGui::Combo( "##splinefillgrid", &r.fillGrid, grids, 3 );
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Its pavements and fill are tiled as one pattern, so their rows meet in line.\nLongest Side: the rows run along its longest side, a whole row at its kerb.\nSquare to World: along the world's axes.\nAngle: turned to Grid Angle." );
	const sSplineFill* pFill = nullptr;
	for ( const sSplineFill& f : g_SplineFills ) if ( f.si == si && f.cells > 0 ) pFill = &f;
	const float longest = pFill ? fmodf( atan2f( pFill->longAz, pFill->longAx ) * 57.29578f + 360.0f, 180.0f ) : 0.0f;
	if ( r.fillGrid == SPLINE_FILLGRID_ANGLE )
	{
		spline_row( "Grid Angle" );
		bChanged |= ImGui::SliderFloat( "##splinefillangle", &r.fillAngle, 0.0f, 180.0f, "%.1f deg" );
		if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The rows' way, in degrees from the world's x toward z" );
		if ( pFill )
		{
			ImGui::SetCursorPosX( fRowFieldX );
			ImGui::TextDisabled( "Its longest side: %.1f deg", longest );
		}
	}
	else if ( r.fillGrid == SPLINE_FILLGRID_LONGEST && pFill )
	{
		ImGui::SetCursorPosX( fRowFieldX );
		ImGui::TextDisabled( "Rows at %.1f deg", longest );
	}
	return bChanged;
}

// the Preset row (a road's or a river's), and Save as Preset
static void spline_rowpreset( sSpline& s )
{
	if ( !g_bSplinePresetsLoaded ) spline_loadpresets();
	char preview[ 96 ];
	if ( !s.preset[0] ) strcpy_s( preview, 96, "Choose a preset" );
	else sprintf_s( preview, 96, "%s%s", s.preset, spline_presetsignature( s ) != s.presetSignature ? " (edited)" : "" );
	spline_row( "Preset" );
	if ( ImGui::BeginCombo( "##splinepreset", preview ) )
	{
		for ( const sSplinePreset& p : g_SplinePresets )
		{
			if ( p.kind != s.kind ) continue;
			char label[ 96 ];
			sprintf_s( label, 96, "%s%s##splinepreset%s", p.name.c_str(), p.bUser ? " (yours)" : "", p.name.c_str() );
			if ( ImGui::Selectable( label, _stricmp( p.name.c_str(), s.preset ) == 0 ) )
			{
				spline_applypreset( s, p );
				spline_modified();
			}
		}
		ImGui::EndCombo();
	}
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", s.kind == SPLINE_KIND_ROAD ? "Sets the road's width, shape, textures and layers (streetlights, decals) from a preset; change any of them after.\nTextures come from this level's paint palette, entities from your entity bank (your own first)." : "Sets the river's size, water, textures and layers (rocks) from a preset; change any of them after.\nTextures come from this level's paint palette, entities from your entity bank (your own first)." );
	static char saveName[ 64 ] = "";
	static bool bConfirmUsers = false;
	static bool bUpdateEdited = true;
	ImGui::SetCursorPosX( fRowFieldX );
	if ( ImGui::StyleButton( "Save as Preset...##splinesavepreset", ImVec2( fRowRight - fRowFieldX, 0 ) ) )
	{
		strcpy_s( saveName, 64, s.preset );
		bConfirmUsers = false;
		bUpdateEdited = true;
		ImGui::OpenPopup( "##splinesavepresetpopup" );
	}
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Keep these settings, textures and layers as a preset of your own (editors\\splinepresets.txt in your writable Files folder)" );
	if ( ImGui::BeginPopup( "##splinesavepresetpopup" ) )
	{
		// the level's other splines set from a preset of this name are updated with it, once the user agrees
		const std::string trimmed = spline_trim( saveName );
		int edited = 0;
		const int users = trimmed.size() > 0 ? spline_presetusers( s, trimmed.c_str(), &edited ) : 0;
		if ( bConfirmUsers && users > 0 )
		{
			const bool bRoad = s.kind == SPLINE_KIND_ROAD;
			ImGui::PushTextWrapPos( ImGui::GetCursorPosX() + 320.0f );
			ImGui::Text( "%d other %s in this level %s set from \"%s\".", users, bRoad ? ( users == 1 ? "road" : "roads" ) : ( users == 1 ? "river" : "rivers" ), users == 1 ? "was" : "were", trimmed.c_str() );
			ImGui::TextUnformatted( users == 1 ? "Saving sets it from the preset again: these settings, textures and layers. Its nodes, and any frozen layers, stay." : "Saving sets them from the preset again: these settings, textures and layers. Their nodes, and any frozen layers, stay." );
			ImGui::PopTextWrapPos();
			if ( edited > 0 )
			{
				char label[ 96 ];
				sprintf_s( label, 96, "Also the %d edited since (their edits are lost)##splineupdateedited", edited );
				ImGui::Checkbox( label, &bUpdateEdited );
			}
			if ( ImGui::StyleButton( "Save and Update##splinesaveupdate", ImVec2( 130.0f, 0 ) ) )
			{
				if ( spline_saveaspreset( s, trimmed.c_str() ) ) spline_updatepresetusers( s, trimmed.c_str(), bUpdateEdited );
				spline_modified();
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if ( ImGui::StyleButton( "Back##splinesaveback", ImVec2( 80.0f, 0 ) ) ) bConfirmUsers = false;
			ImGui::SameLine();
			if ( ImGui::StyleButton( "Cancel##splinesaveupdatecancel", ImVec2( 80.0f, 0 ) ) ) ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
			return;
		}
		bConfirmUsers = false;
		ImGui::TextUnformatted( "Preset name" );
		ImGui::SetNextItemWidth( 260.0f );
		ImGui::InputText( "##splinepresetname", saveName, 64 );
		const int mine = spline_findpreset( g_SplineUserPresets, s.kind, saveName );
		if ( mine >= 0 ) ImGui::TextUnformatted( "Replaces your preset of that name." );
		else if ( spline_findpreset( g_SplineBuiltInPresets, s.kind, saveName ) >= 0 ) ImGui::TextUnformatted( "Replaces the built-in preset of that name, for you." );
		if ( users > 0 ) ImGui::Text( "%d other %s here %s set from it: Save asks before updating %s.", users, s.kind == SPLINE_KIND_ROAD ? ( users == 1 ? "road" : "roads" ) : ( users == 1 ? "river" : "rivers" ), users == 1 ? "was" : "were", users == 1 ? "it" : "them" );
		if ( ImGui::StyleButton( "Save##splinepresetsave", ImVec2( 80.0f, 0 ) ) && trimmed.size() > 0 )
		{
			if ( users > 0 ) bConfirmUsers = true;
			else
			{
				spline_saveaspreset( s, trimmed.c_str() );
				spline_modified();
				ImGui::CloseCurrentPopup();
			}
		}
		if ( mine >= 0 )
		{
			ImGui::SameLine();
			if ( ImGui::StyleButton( "Delete Mine##splinepresetdelete", ImVec2( 110.0f, 0 ) ) )
			{
				g_SplineUserPresets.erase( g_SplineUserPresets.begin() + mine );
				spline_savepresetfile();
				spline_loadpresets();
				ImGui::CloseCurrentPopup();
			}
			if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Delete your preset of this name (a built-in one of the name comes back)" );
		}
		ImGui::SameLine();
		if ( ImGui::StyleButton( "Cancel##splinepresetcancel", ImVec2( 80.0f, 0 ) ) ) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
}

//
// Undo
//

// a spline as the user set it (what an undo puts back), and how its bake stood: 0 not baked, 1 baked as it is, 2 baked
// before it last changed (Update as I Edit off)
struct sSplineDef
{
	int id = 0;
	char name[64] = "";
	int kind = SPLINE_KIND_NONE;
	int curve = SPLINE_CURVE_SMOOTH;
	int closed = 0;
	std::vector<sSplineNode> nodes;
	sSplineRoad road;
	sSplineRiver river;
	std::vector<sSplineLayer> layers;
	char preset[64] = "";
	uint64_t presetSignature = 0;
	int bakeState = 0;
};

// one undo or redo step: the splines it changed as they were (one that didn't exist then is marked so), the list's order
// and the spline selected
struct sSplineUndoState
{
	bool bExists = false;
	sSplineDef def;
};
struct sSplineUndoEvent
{
	int generation = 0;
	std::vector<int> order;
	std::vector<sSplineUndoState> states;
	int selected = 0;
};

static std::vector<sSplineDef> g_SplineUndoBase; // the splines as of the last step
static int g_iSplineUndoBaseSelected = 0;
static bool g_bSplineUndoBaseSet = false;
static int g_iSplineUndoGeneration = 1; // a level's steps do nothing in another (the editor keeps its undo list for a new level)

static int spline_bakestate( const sSpline& s )
{
	if ( s.baked.empty() && s.bakedTrees.empty() ) return 0;
	return spline_signature( s ) == s.bakedSignature ? 1 : 2;
}

static void spline_getdef( const sSpline& s, sSplineDef& def )
{
	def.id = s.id;
	memcpy( def.name, s.name, sizeof(def.name) );
	def.kind = s.kind;
	def.curve = s.curve;
	def.closed = s.closed;
	def.nodes = s.nodes;
	def.road = s.road;
	def.river = s.river;
	def.layers = s.layers;
	memcpy( def.preset, s.preset, sizeof(def.preset) );
	def.presetSignature = s.presetSignature;
	def.bakeState = spline_bakestate( s );
}

static void spline_setdef( sSpline& s, const sSplineDef& def )
{
	s.id = def.id;
	memcpy( s.name, def.name, sizeof(s.name) );
	s.kind = def.kind;
	s.curve = def.curve;
	s.closed = def.closed;
	s.nodes = def.nodes;
	s.road = def.road;
	s.river = def.river;
	s.layers = def.layers;
	memcpy( s.preset, def.preset, sizeof(s.preset) );
	s.presetSignature = def.presetSignature;
}

static bool spline_samedef( const sSpline& s, const sSplineDef& def )
{
	if ( s.kind != def.kind || s.curve != def.curve || s.closed != def.closed || memcmp( s.name, def.name, sizeof(s.name) ) != 0 ) return false;
	if ( memcmp( s.preset, def.preset, sizeof(s.preset) ) != 0 || s.presetSignature != def.presetSignature ) return false;
	if ( s.nodes.size() != def.nodes.size() || s.layers.size() != def.layers.size() ) return false;
	if ( !s.nodes.empty() && memcmp( s.nodes.data(), def.nodes.data(), s.nodes.size() * sizeof(sSplineNode) ) != 0 ) return false;
	if ( !s.layers.empty() && memcmp( s.layers.data(), def.layers.data(), s.layers.size() * sizeof(sSplineLayer) ) != 0 ) return false;
	return memcmp( &s.road, &def.road, sizeof(s.road) ) == 0 && memcmp( &s.river, &def.river, sizeof(s.river) ) == 0;
}

static int spline_indexofid( int id )
{
	for ( int si = 0; si < (int)g_Splines.size(); si++ ) if ( g_Splines[ si ].id == id ) return si;
	return -1;
}

static int spline_selectedid( void )
{
	return g_iSplineSelected >= 0 && g_iSplineSelected < (int)g_Splines.size() ? g_Splines[ g_iSplineSelected ].id : 0;
}

static int g_iSplineUndoPushes = 0, g_iSplineUndoPerforms = 0; // the harness's SPLINE_INFO reports them

static void spline_undosetbase( void )
{
	g_SplineUndoBase.resize( g_Splines.size() );
	for ( size_t si = 0; si < g_Splines.size(); si++ ) spline_getdef( g_Splines[ si ], g_SplineUndoBase[ si ] );
	g_iSplineUndoBaseSelected = spline_selectedid();
	g_bSplineUndoBaseSet = true;
}

// once an edit is finished (nothing dragged or being edited), what changed since the last step becomes the next step on
// the editor's undo list: the splines it changed as they were before. Every edit in the panel and the view is caught so
static void spline_undocommit( void )
{
	if ( !g_bSplineUndoBaseSet ) { spline_undosetbase(); return; }
	if ( iDragNode >= 0 || ImGui::IsAnyItemActive() ) return;
	std::unordered_map<int, int> baseIndex;
	for ( int bi = 0; bi < (int)g_SplineUndoBase.size(); bi++ ) baseIndex[ g_SplineUndoBase[ bi ].id ] = bi;
	std::vector<sSplineUndoState> states;
	bool bOrder = g_Splines.size() != g_SplineUndoBase.size();
	std::unordered_set<int> liveIds;
	for ( int si = 0; si < (int)g_Splines.size(); si++ )
	{
		const sSpline& s = g_Splines[ si ];
		liveIds.insert( s.id );
		auto it = baseIndex.find( s.id );
		if ( it == baseIndex.end() )
		{
			sSplineUndoState state;
			state.def.id = s.id;
			states.push_back( state );
			continue;
		}
		sSplineDef& base = g_SplineUndoBase[ it->second ];
		if ( it->second != si ) bOrder = true;
		if ( spline_samedef( s, base ) )
		{
			base.bakeState = spline_bakestate( s ); // an Apply, or a bake that had to wait, isn't a step of its own
			continue;
		}
		sSplineUndoState state;
		state.bExists = true;
		state.def = base;
		states.push_back( state );
	}
	for ( const sSplineDef& base : g_SplineUndoBase )
	{
		if ( liveIds.count( base.id ) ) continue;
		sSplineUndoState state;
		state.bExists = true;
		state.def = base;
		states.push_back( state );
	}
	if ( states.empty() && !bOrder )
	{
		g_iSplineUndoBaseSelected = spline_selectedid();
		return;
	}
	sSplineUndoEvent* pEvent = new sSplineUndoEvent;
	pEvent->generation = g_iSplineUndoGeneration;
	for ( const sSplineDef& base : g_SplineUndoBase ) pEvent->order.push_back( base.id );
	pEvent->states.swap( states );
	pEvent->selected = g_iSplineUndoBaseSelected;
	undosys_clearredostack();
	undosys_addevent( eUndoSys_Spline, eUndoSys_Spline_Change, pEvent );
	g_iSplineUndoPushes++;
	spline_undosetbase();
}

// performs an undo or redo step from the editor's undo system: its opposite (these splines as they are now) goes on the
// other list first, then the splines it holds are put back, deleted or made again, the list is ordered as it was, and each
// one's bake is made to stand as it did. The layers place again, and a river's water is built again, by themselves
void spline_performundoredo( void* pEventData )
{
	g_iSplineUndoPerforms++;
	sSplineUndoEvent* pEvent = (sSplineUndoEvent*)pEventData;
	if ( !pEvent ) return;
	if ( pEvent->generation != g_iSplineUndoGeneration )
	{
		delete pEvent;
		return;
	}
	sSplineUndoEvent* pOpposite = new sSplineUndoEvent;
	pOpposite->generation = g_iSplineUndoGeneration;
	for ( const sSpline& s : g_Splines ) pOpposite->order.push_back( s.id );
	pOpposite->selected = spline_selectedid();
	for ( const sSplineUndoState& state : pEvent->states )
	{
		sSplineUndoState now;
		const int si = spline_indexofid( state.def.id );
		now.bExists = si >= 0;
		if ( si >= 0 ) spline_getdef( g_Splines[ si ], now.def );
		else now.def.id = state.def.id;
		pOpposite->states.push_back( now );
	}
	undosys_addevent( eUndoSys_Spline, eUndoSys_Spline_Change, pOpposite );

	// nothing half done carries over
	iDragSpline = iDragNode = -1;
	iDragHandle = 0;
	bDrawing = false;
	bConnectMode = false;

	for ( const sSplineUndoState& state : pEvent->states )
	{
		if ( state.bExists ) continue;
		const int si = spline_indexofid( state.def.id );
		if ( si >= 0 ) spline_deletespline( si );
	}
	for ( const sSplineUndoState& state : pEvent->states )
	{
		if ( !state.bExists ) continue;
		const int si = spline_indexofid( state.def.id );
		if ( si >= 0 )
		{
			spline_setdef( g_Splines[ si ], state.def );
			continue;
		}
		sSpline s;
		spline_setdef( s, state.def );
		g_Splines.push_back( s );
		if ( state.def.id >= g_iSplineNextID ) g_iSplineNextID = state.def.id + 1;
	}
	{
		std::unordered_map<int, int> index;
		for ( int si = 0; si < (int)g_Splines.size(); si++ ) index[ g_Splines[ si ].id ] = si;
		std::vector<char> used( g_Splines.size(), 0 );
		std::vector<sSpline> ordered;
		ordered.reserve( g_Splines.size() );
		for ( int id : pEvent->order )
		{
			auto it = index.find( id );
			if ( it == index.end() || used[ it->second ] ) continue;
			used[ it->second ] = 1;
			ordered.push_back( std::move( g_Splines[ it->second ] ) );
		}
		for ( size_t si = 0; si < g_Splines.size(); si++ ) if ( !used[ si ] ) ordered.push_back( std::move( g_Splines[ si ] ) );
		g_Splines.swap( ordered );
		// a baked spline whose place in the list changed is baked again (the order decides which road a junction pins)
		for ( int si = 0; si < (int)g_Splines.size(); si++ )
		{
			const sSpline& moved = g_Splines[ si ];
			auto it = index.find( moved.id );
			if ( it != index.end() && it->second != si && (!moved.baked.empty() || !moved.bakedTrees.empty()) ) g_SplineForceBake.insert( moved.id );
		}
	}
	// the bake as it stood: taken away if it wasn't baked, baked again if it was baked as it is (or is made again), left as
	// it is if its bake was already behind it
	for ( const sSplineUndoState& state : pEvent->states )
	{
		if ( !state.bExists ) continue;
		const int si = spline_indexofid( state.def.id );
		if ( si < 0 ) continue;
		sSpline& s = g_Splines[ si ];
		const bool bBaked = !s.baked.empty() || !s.bakedTrees.empty();
		if ( state.def.bakeState == 0 )
		{
			if ( bBaked ) spline_unbake( si );
			s.bakedSignature = 0;
			g_SplineForceBake.erase( s.id );
		}
		else if ( state.def.bakeState == 1 || !bBaked )
		{
			if ( !bBaked || spline_signature( s ) != s.bakedSignature ) g_SplineForceBake.insert( s.id );
		}
	}
	g_iSplineSelected = pEvent->selected ? spline_indexofid( pEvent->selected ) : -1;
	g_iSplineNodeSelected = -1;
	g_iSplineSegSelected = -1;
	g.projectmodified = 1;
	delete pEvent;
	spline_undosetbase();
}

// the undo system frees a step it no longer holds
void spline_undodelete( void* pEventData )
{
	delete (sSplineUndoEvent*)pEventData;
}

// the editor, every frame: with the Roads and Rivers panel not drawn, a spline's undo or redo still bakes and places
void spline_editorupdate( void )
{
	static bool bHooked = false;
	if ( !bHooked )
	{
		bHooked = true;
		GGGrass::GGGrass_SetPaintHook( spline_keepoffgrass );
		GGTrees::GGTrees_SetPaintHook( spline_keepofftrees );
	}
	if ( ImGui::GetFrameCount() - g_iSplinePanelFrame <= 2 ) return;
	spline_bakechanged();
	spline_placechanged();
}

// Update as I Edit, Apply and Remove for a road or a river, and what its bake holds
static void spline_rowbake( sSpline& s, int* pAutoApply, const char* pWhat, float w )
{
	bool bAuto = *pAutoApply != 0;
	ImGui::SetCursorPosX( fRowLabelX );
	if ( ImGui::Checkbox( "Update as I Edit##splineautoapply", &bAuto ) ) *pAutoApply = bAuto ? 1 : 0;
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Bake it into the terrain again whenever it changes" );
	ImGui::SetCursorPosX( fRowLabelX );
	if ( ImGui::StyleButton( "Apply##splineapply", ImVec2( w * 0.45f, 0 ) ) ) iApplySpline = g_iSplineSelected;
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Bake it into the terrain now" );
	ImGui::SameLine();
	char remove[ 64 ];
	sprintf_s( remove, 64, "Remove %s##splineremove", pWhat );
	if ( ImGui::StyleButton( remove, ImVec2( w * 0.45f, 0 ) ) )
	{
		spline_unbake( g_iSplineSelected );
		s.kind = SPLINE_KIND_NONE;
		s.bakedSignature = spline_signature( s );
		spline_modified();
	}
	if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Take it out of the terrain and keep the spline as a line" );
	if ( s.baked.empty() ) ImGui::TextWrapped( "%s", *pAutoApply ? "Not baked yet." : "Not baked: press Apply." );
	else if ( !s.plantedTrees.empty() ) ImGui::Text( "Baked: %d texels, %d trees hidden, %d planted%s", (int)s.baked.size(), (int)s.bakedTrees.size(), (int)s.plantedTrees.size(), spline_signature( s ) != s.bakedSignature ? " (changed)" : "" );
	else ImGui::Text( "Baked: %d texels, %d trees hidden%s", (int)s.baked.size(), (int)s.bakedTrees.size(), spline_signature( s ) != s.bakedSignature ? " (changed)" : "" );
}

// splits a spline in two at a node (spline_merge the other way): the nodes up to it stay, it and those after it go to a new
// spline with the same settings and layers (a frozen layer's entities stay with this one), the two joined at it as two roads
// meeting there (Alt-drag pulls them apart); both bake and place again. A closed spline opens at the node instead. Returns
// the new spline's index (this one's for a closed one opened), -1 at an end
static int spline_split( int si, int ni )
{
	sSpline& s = g_Splines[ si ];
	if ( ni < 0 || ni >= (int)s.nodes.size() || s.nodes.size() < 3 ) return -1;
	if ( s.closed )
	{
		std::rotate( s.nodes.begin(), s.nodes.begin() + ni, s.nodes.end() );
		s.nodes.push_back( s.nodes[ 0 ] );
		s.closed = 0;
		spline_modified();
		return si;
	}
	if ( spline_isend( s, ni ) ) return -1;
	spline_unplace( s );
	spline_unbake( si );
	sSplineDef def;
	spline_getdef( s, def );
	const bool bAsPreset = s.preset[0] && spline_presetsignature( s ) == s.presetSignature;
	def.id = g_iSplineNextID++;
	char name[ 64 ];
	sprintf_s( name, 64, "%.56s (2)", s.name );
	memcpy( def.name, name, sizeof(def.name) );
	def.nodes.assign( s.nodes.begin() + ni, s.nodes.end() );
	def.layers.clear();
	for ( const sSplineLayer& layer : s.layers ) if ( !layer.frozen ) def.layers.push_back( layer );
	s.nodes.resize( ni + 1 );
	s.skipped.clear(); // the detached slots counted along the whole spline
	s.placedSignature = 0;
	sSpline b;
	spline_setdef( b, def );
	if ( bAsPreset ) b.presetSignature = spline_presetsignature( b ); // still as its preset set it, without the frozen layers
	g_Splines.push_back( b );
	const int bi = (int)g_Splines.size() - 1;
	spline_join( si, ni, bi, 0 );
	spline_cleanjunctions();
	spline_modified();
	return bi;
}

void spline_imgui_panel( float w )
{
	// edit mode ends when another terrain tool is chosen, or when the panel was not shown
	const int frame = ImGui::GetFrameCount();
	if ( frame - g_iSplinePanelFrame > 2 || bForceKey2 ) g_bSplineEditMode = false;
	if ( frame - g_iSplinePanelFrame > 2 || !bExternal_Entities_Window ) g_bLibraryPickEntity = false;
	g_iSplinePanelFrame = frame;
	if ( g_iSplineSelected >= (int)g_Splines.size() ) { g_iSplineSelected = -1; g_iSplineNodeSelected = -1; }
	if ( g_iSplineSelected >= 0 && g_iSplineNodeSelected >= (int)g_Splines[ g_iSplineSelected ].nodes.size() ) g_iSplineNodeSelected = -1;
	if ( g_iSplineSelected < 0 || g_iSplineSegSelected >= spline_segments( g_Splines[ g_iSplineSelected ] ) ) g_iSplineSegSelected = -1;

	// the section open stops the terrain's brush (its settings are edited over the 3D view), and choosing a terrain tool
	// closes it, so that tool's brush works again
	if ( bForceKey2 ) ImGui::SetNextItemOpen( false, ImGuiCond_Always );
	else if ( g_iSplineHarnessOpen ) ImGui::SetNextItemOpen( g_iSplineHarnessOpen == 1, ImGuiCond_Always );
	const bool bSectionOpen = ImGui::StyleCollapsingHeader( "Roads", 0 );
	if ( g_iSplineHarnessOpen == 1 && bSectionOpen && !g_Splines.empty() ) g_bSplineEditMode = true;
	g_iSplineHarnessOpen = 0;
	if ( !bSectionOpen ) g_bSplineEditMode = false;
	if ( bSectionOpen )
	{
		ImGui::Indent( 10 );
		// Edit Splines once there is a spline to edit (New Spline turns it on)
		if ( g_Splines.empty() ) g_bSplineEditMode = false;
		else if ( ImGui::Checkbox( "Edit Splines##splineeditmode", &g_bSplineEditMode ) )
		{
			bConnectMode = false;
		}
		if ( !g_Splines.empty() && ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Click the terrain to add nodes and drag them. Shift+click the curve inserts a node, Ctrl+click deletes one.\nA dragged node snaps due north, south, east or west of a node beside it when close (green lines); hold Ctrl to place it freely.\nA dragged node snaps to another spline's node or curve and joins it (a T junction or a crossing); Alt+drag pulls it out again.\nAn end dropped on the spline's other end closes it. Alt+drag a Bezier handle to break the pair." );

		if ( g_bSplineEditMode && bDrawing ) ImGui::TextWrapped( "%s", "Drawing: click the terrain to add nodes, or another spline's node or curve to join it. Esc to stop." );
		if ( ImGui::StyleButton( "New Spline##splinenew", ImVec2( w * 0.45f, 0 ) ) )
		{
			g_iSplineSelected = spline_new();
			g_iSplineNodeSelected = -1;
			g_bSplineEditMode = true;
			bDrawing = true;
			spline_modified();
		}
		ImGui::SameLine();
		if ( ImGui::StyleButton( "Delete Spline##splinedelete", ImVec2( w * 0.45f, 0 ) ) && g_iSplineSelected >= 0 )
		{
			spline_deletespline( g_iSplineSelected );
		}
		if ( ImGui::StyleButton( "Fill Block##splinefill", ImVec2( w * 0.45f, 0 ) ) )
		{
			g_iSplineSelected = spline_new();
			sSpline& fill = g_Splines[ g_iSplineSelected ];
			fill.kind = SPLINE_KIND_FILL;
			sprintf_s( fill.name, 64, "Fill %d", fill.id );
			g_iSplineNodeSelected = -1;
			g_bSplineEditMode = true;
			bDrawing = true;
			spline_modified();
		}
		if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Then click inside a block closed in by roads with pavements: their pavements are carried on over the whole block.\nIt follows the roads when they move; drag its point to fill another block, delete it to take the fill away." );

		if ( !g_Splines.empty() )
		{
			ImGui::BeginChild( "##splinelist", ImVec2( 0, ImGui::GetFontSize() * 6.0f ), true );
			for ( int si = 0; si < (int)g_Splines.size(); si++ )
			{
				char label[ 96 ];
				sprintf_s( label, 96, "%s##spline%d", g_Splines[ si ].name, g_Splines[ si ].id );
				if ( ImGui::Selectable( label, si == g_iSplineSelected ) )
				{
					g_iSplineSelected = si;
					g_iSplineNodeSelected = -1;
					g_iSplineSegSelected = -1;
					bDrawing = false;
				}
			}
			ImGui::EndChild();

			// the list's order is the bake's: at a junction the later road is pinned to the earlier one's surface and stops
			// its lines at its edge, so moving a road up makes it the main road; the two swapped are baked again (with the
			// splines joined to them)
			const char* pOrderTip = "Roads earlier in the list win at a junction: a later road is pinned to the earlier one's surface there and stops its lines at its edge.\nMove the main road above the roads that join or cross it.";
			int swapWith = -1;
			if ( ImGui::StyleButton( "Move Up##splinemoveup", ImVec2( w * 0.45f, 0 ) ) && g_iSplineSelected > 0 ) swapWith = g_iSplineSelected - 1;
			if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", pOrderTip );
			ImGui::SameLine();
			if ( ImGui::StyleButton( "Move Down##splinemovedown", ImVec2( w * 0.45f, 0 ) ) && g_iSplineSelected >= 0 && g_iSplineSelected + 1 < (int)g_Splines.size() ) swapWith = g_iSplineSelected + 1;
			if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", pOrderTip );
			if ( swapWith >= 0 )
			{
				std::swap( g_Splines[ g_iSplineSelected ], g_Splines[ swapWith ] );
				for ( int si : { g_iSplineSelected, swapWith } )
				{
					const sSpline& moved = g_Splines[ si ];
					if ( !moved.baked.empty() || !moved.bakedTrees.empty() ) g_SplineForceBake.insert( moved.id );
				}
				g_iSplineSelected = swapWith;
				g_iSplineNodeSelected = -1;
				g_iSplineSegSelected = -1;
				spline_modified();
			}
			// to the top in one go: baked again with each spline it moved above, as that many Move Ups would
			if ( ImGui::StyleButton( "Move to Top##splinemovetop", ImVec2( w * 0.9f + ImGui::GetStyle().ItemSpacing.x, 0 ) ) && g_iSplineSelected > 0 && g_iSplineSelected < (int)g_Splines.size() )
			{
				for ( int si = 0; si <= g_iSplineSelected; si++ )
				{
					const sSpline& moved = g_Splines[ si ];
					if ( !moved.baked.empty() || !moved.bakedTrees.empty() ) g_SplineForceBake.insert( moved.id );
				}
				std::rotate( g_Splines.begin(), g_Splines.begin() + g_iSplineSelected, g_Splines.begin() + g_iSplineSelected + 1 );
				g_iSplineSelected = 0;
				g_iSplineNodeSelected = -1;
				g_iSplineSegSelected = -1;
				spline_modified();
			}
			if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", pOrderTip );
		}

		if ( g_iSplineSelected >= 0 )
		{
			sSpline& s = g_Splines[ g_iSplineSelected ];
			spline_rowcolumns();

			// what is picked on the spline comes first: a node, or else the segment between two nodes (clicked on its curve)
			if ( g_iSplineNodeSelected >= 0 )
			{
				sSplineNode& node = s.nodes[ g_iSplineNodeSelected ];
				ImGui::Separator();
				ImGui::Text( "Node %d of %d", g_iSplineNodeSelected + 1, (int)s.nodes.size() );
				// the selected node's position typed, in world units (as Lua and the logs give positions). It stays on the
				// ground, and other splines' nodes at its junction move with it; the bake waits until the field is left
				float x = node.x, z = node.z;
				spline_row( "Node X" );
				bool bMoved = ImGui::InputFloat( "##splinenodex", &x, 0.0f, 0.0f, "%.1f" );
				if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The selected node's X position, in world units" );
				spline_row( "Node Z" );
				bMoved |= ImGui::InputFloat( "##splinenodez", &z, 0.0f, 0.0f, "%.1f" );
				if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The selected node's Z position, in world units" );
				if ( bMoved )
				{
					float heldY = 0;
					const bool bHeld = spline_nodeheld( node, &heldY );
					spline_movenode( g_iSplineSelected, g_iSplineNodeSelected, x, bHeld ? heldY : spline_groundy( x, z ), z );
					spline_modified();
				}
				if ( s.kind == SPLINE_KIND_ROAD )
				{
					// its height held: the road built up or cut down to it and the terrain sculpted to meet it, rather than the
					// road following the ground there; at a junction every road meeting there holds it (set on all its nodes)
					float heldY = node.y;
					bool bHold = node.junction ? spline_junctionheld( node.junction, &heldY ) : (node.flags & SPLINE_NODE_HOLDHEIGHT) != 0;
					auto setHold = [&node]( bool bOn, float y )
					{
						for ( sSpline& other : g_Splines )
						{
							for ( sSplineNode& n : other.nodes )
							{
								if ( &n != &node && (node.junction == 0 || n.junction != node.junction) ) continue;
								if ( bOn ) n.flags |= SPLINE_NODE_HOLDHEIGHT;
								else n.flags &= ~SPLINE_NODE_HOLDHEIGHT;
								n.y = y;
							}
						}
					};
					ImGui::SetCursorPosX( fRowLabelX );
					if ( ImGui::Checkbox( "Hold Height##splinenodehold", &bHold ) )
					{
						setHold( bHold, bHold ? spline_groundy( node.x, node.z ) : node.y );
						spline_modified();
					}
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", node.junction ? "Every road meeting at this junction goes through it at this Height, built up or cut down to it, and\nthe terrain is sculpted to meet them, rather than the roads following the ground here. It starts at\nthe ground's height (an earlier road's surface there). The Max Grade still holds between held nodes and the ends." : "The road goes through this node at its Height, built up or cut down to it, and the terrain is\nsculpted to meet it, rather than the road following the ground here. It starts at the ground's height.\nThe Max Grade still holds between held nodes and the ends, so a road given too little length to\nclimb to a height gets steeper next to the end or held node it can't move." );
					if ( bHold )
					{
						float y = heldY;
						spline_row( "Height" );
						if ( ImGui::InputFloat( "##splinenodey", &y, 0.0f, 0.0f, "%.1f" ) )
						{
							setHold( true, y );
							spline_modified();
						}
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", node.junction ? "The height every road holds at this junction, in world units (as Lua and the logs give positions)" : "The height the road holds at this node, in world units (as Lua and the logs give positions)" );
					}
				}
				if ( s.kind == SPLINE_KIND_ROAD ? !s.road.autoApply : (s.kind == SPLINE_KIND_RIVER && !s.river.autoApply) )
				{
					// Update as I Edit is off (in the spline's settings): a moved node is baked by Apply
					ImGui::SetCursorPosX( fRowFieldX );
					if ( ImGui::StyleButton( "Apply##splineapplynode", ImVec2( w * 0.45f, 0 ) ) ) iApplySpline = g_iSplineSelected;
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Bake the spline into the terrain now (Update as I Edit is off in its settings)" );
				}
				if ( node.junction )
				{
					int others = -1;
					for ( sSpline& other : g_Splines )
						for ( sSplineNode& n : other.nodes )
							if ( n.junction == node.junction ) others++;
					ImGui::Text( "Joined with %d other node%s", others, others == 1 ? "" : "s" );
					if ( ImGui::StyleButton( "Detach##splinedetach", ImVec2( w * 0.45f, 0 ) ) )
					{
						node.junction = 0;
						spline_cleanjunctions();
						spline_modified();
					}
					// an end joined to another spline's end can become one spline through that point
					if ( spline_isend( s, g_iSplineNodeSelected ) )
					{
						for ( int sj = 0; sj < (int)g_Splines.size(); sj++ )
						{
							if ( sj == g_iSplineSelected ) continue;
							const sSpline& other = g_Splines[ sj ];
							for ( int nj = 0; nj < (int)other.nodes.size(); nj++ )
							{
								if ( other.nodes[ nj ].junction != node.junction || !spline_isend( other, nj ) ) continue;
								char label[ 128 ];
								sprintf_s( label, 128, "Merge with %s##splinemerge%d", other.name, other.id );
								if ( ImGui::StyleButton( label, ImVec2( w * 0.92f, 0 ) ) )
								{
									spline_merge( g_iSplineSelected, g_iSplineNodeSelected, sj, nj, true );
									sj = (int)g_Splines.size();
									break;
								}
							}
						}
					}
				}
				if ( g_iSplineSelected >= 0 && g_iSplineNodeSelected >= 0 && spline_isend( g_Splines[ g_iSplineSelected ], g_iSplineNodeSelected ) )
				{
					if ( ImGui::StyleButton( bConnectMode ? "Click another spline's end...##splineconnect" : "Connect to Another End##splineconnect", ImVec2( w * 0.92f, 0 ) ) )
					{
						bConnectMode = !bConnectMode;
						g_bSplineEditMode = true;
					}
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Join this end to another spline's end with a new segment between them, making one spline" );
				}
				if ( g_iSplineSelected >= 0 && g_iSplineNodeSelected >= 0 )
				{
					sSpline& sel = g_Splines[ g_iSplineSelected ];
					const bool bNodeBezier = spline_handleshown( sel, g_iSplineNodeSelected, 1 ) || spline_handleshown( sel, g_iSplineNodeSelected, 2 );
					if ( bNodeBezier && ImGui::StyleButton( "Smooth Handles##splinesmoothhandles", ImVec2( w * 0.45f, 0 ) ) )
					{
						sSpline smooth = sel;
						smooth.curve = SPLINE_CURVE_SMOOTH;
						for ( sSplineNode& sn : smooth.nodes ) sn.segCurve = -1;
						sSplineNode& n = sel.nodes[ g_iSplineNodeSelected ];
						spline_handles( smooth, g_iSplineNodeSelected, &n.inX, &n.inZ, &n.outX, &n.outZ );
						n.flags &= ~SPLINE_NODE_BROKEN;
						spline_modified();
					}
					if ( bNodeBezier ) ImGui::SameLine();
					if ( ImGui::StyleButton( "Delete Node##splinedeletenode", ImVec2( w * 0.45f, 0 ) ) )
					{
						spline_deletenode( g_iSplineSelected, g_iSplineNodeSelected );
					}
					else if ( g_iSplineSelected < (int)g_Splines.size() && g_iSplineNodeSelected < (int)g_Splines[ g_iSplineSelected ].nodes.size()
						&& g_Splines[ g_iSplineSelected ].nodes.size() >= 3
						&& (g_Splines[ g_iSplineSelected ].closed || !spline_isend( g_Splines[ g_iSplineSelected ], g_iSplineNodeSelected )) )
					{
						if ( ImGui::StyleButton( g_Splines[ g_iSplineSelected ].closed ? "Open at Node##splinesplit" : "Split at Node##splinesplit", ImVec2( w * 0.45f, 0 ) ) )
						{
							const bool bClosed = g_Splines[ g_iSplineSelected ].closed != 0;
							const int made = spline_split( g_iSplineSelected, g_iSplineNodeSelected );
							if ( made >= 0 && !bClosed ) g_iSplineNodeSelected = (int)g_Splines[ g_iSplineSelected ].nodes.size() - 1;
							else if ( made >= 0 ) g_iSplineNodeSelected = 0;
							g_iSplineSegSelected = -1;
						}
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", g_Splines[ g_iSplineSelected ].closed ? "Open the loop at this node: its two ends both here" : "Split the spline in two here: the part after this node becomes a new spline with the same settings and layers, joined to this one at the node (Alt-drag pulls them apart)" );
					}
				}
			}
			else if ( g_iSplineSegSelected >= 0 && g_iSplineSegSelected < (int)s.nodes.size() )
			{
				// the picked segment's own curve (a Bezier one starts from the shape it has now) and markings, and splitting it
				ImGui::Separator();
				ImGui::Text( "Segment %d of %d", g_iSplineSegSelected + 1, spline_segments( s ) );
				const char* segCurves[] = { "As the Spline", "Straight", "Smooth", "Bezier" };
				int segCurve = s.nodes[ g_iSplineSegSelected ].segCurve + 1;
				spline_row( "Segment Curve" );
				if ( ImGui::Combo( "##splinesegcurve", &segCurve, segCurves, 4 ) && segCurve - 1 != s.nodes[ g_iSplineSegSelected ].segCurve )
				{
					const int seg = g_iSplineSegSelected;
					const int ib = spline_wrap( s, seg + 1 );
					float c[8];
					spline_controls( s, seg, c );
					s.nodes[ seg ].segCurve = segCurve - 1;
					if ( spline_segcurve( s, seg ) == SPLINE_CURVE_BEZIER )
					{
						s.nodes[ seg ].outX = c[2] - c[0]; s.nodes[ seg ].outZ = c[3] - c[1];
						s.nodes[ ib ].inX = c[4] - c[6]; s.nodes[ ib ].inZ = c[5] - c[7];
					}
					spline_modified();
				}
				if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The curve of the highlighted segment alone; the rest keep the spline's Curve" );
				if ( s.kind == SPLINE_KIND_ROAD )
				{
					const char* segMarks[] = { "As the Road", "None", "Centre Solid", "Centre Dashed" };
					int segMark = s.nodes[ g_iSplineSegSelected ].segMark + 1;
					spline_row( "Segment Markings" );
					if ( ImGui::Combo( "##splinesegmark", &segMark, segMarks, 4 ) && segMark - 1 != s.nodes[ g_iSplineSegSelected ].segMark )
					{
						s.nodes[ g_iSplineSegSelected ].segMark = segMark - 1;
						spline_modified();
					}
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The highlighted segment's own markings: none (a village street), or its centre line solid (a bridge, a crest) or dashed" );
					const char* segPaves[] = { "As the Road", "None", "Left", "Right", "Both" };
					int segPave = s.nodes[ g_iSplineSegSelected ].segPave + 1;
					spline_row( "Segment Pavement" );
					if ( ImGui::Combo( "##splinesegpave", &segPave, segPaves, 5 ) && segPave - 1 != s.nodes[ g_iSplineSegSelected ].segPave )
					{
						s.nodes[ g_iSplineSegSelected ].segPave = segPave - 1;
						spline_modified();
					}
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The highlighted segment's own pavements: none, or only on one side (left and right as seen from the first node);\nthey stop square at its nodes, with the road's width and tile" );
				}
				spline_row( "Pieces" );
				ImGui::SliderInt( "##splinesegpieces", &g_iSplinePieces, 2, 8 );
				if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "How many pieces Subdivide Segment splits the segment into" );
				if ( ImGui::StyleButton( "Subdivide Segment##splinesubdivideseg", ImVec2( w * 0.45f, 0 ) ) )
				{
					spline_subdividesegment( g_iSplineSelected, g_iSplineSegSelected, g_iSplinePieces );
					g_iSplineNodeSelected = -1;
					g_iSplineSegSelected = -1;
				}
				if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Split the highlighted segment between its two nodes" );
			}
		}

		// the whole spline's settings follow (a merge above may have changed which spline is selected). They fold away when a
		// node or segment is picked, so what is being edited stays at the top, and open again when nothing is
		static bool bSplinePickedLast = false;
		bool bSettingsOpen = false;
		if ( g_iSplineSelected >= 0 )
		{
			const sSpline& s = g_Splines[ g_iSplineSelected ];
			char label[ 96 ];
			sprintf_s( label, 96, "Spline Settings: %d nodes, %.0f m###splinesettings", (int)s.nodes.size(), spline_length( s ) / 39.37f );
			ImGui::Separator();
			ImGui::SetCursorPosX( fRowLabelX );
			const bool bPicked = g_iSplineNodeSelected >= 0 || g_iSplineSegSelected >= 0;
			if ( bPicked != bSplinePickedLast ) ImGui::SetNextItemOpen( !bPicked, ImGuiCond_Always );
			bSplinePickedLast = bPicked;
			bSettingsOpen = ImGui::TreeNodeEx( label, ImGuiTreeNodeFlags_DefaultOpen );
			if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The whole spline's settings. They fold away while a node or segment is picked (click the spline in the list to drop it) and open again when nothing is" );
		}
		if ( g_iSplineSelected >= 0 && bSettingsOpen )
		{
			// in two parts, each opened and closed on its own: its design (its shape, what it is, how it is baked) and the
			// entities placed along it
			sSpline& s = g_Splines[ g_iSplineSelected ];
			const bool bDesignOpen = ImGui::TreeNodeEx( "Design##splinedesign", ImGuiTreeNodeFlags_DefaultOpen );
			if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Its shape, what it is (a road, a paved area) and how it is baked into the terrain" );
			if ( bDesignOpen )
			{
				spline_rowcolumns();
				spline_row( "Name" );
				if ( ImGui::InputText( "##splinename", s.name, 64 ) ) spline_modified();
				const char* curves[] = { "Straight", "Smooth", "Bezier" };
				int curve = s.curve;
				spline_row( "Curve" );
				if ( ImGui::Combo( "##splinecurve", &curve, curves, 3 ) && curve != s.curve )
				{
					if ( curve == SPLINE_CURVE_BEZIER ) spline_seedhandles( s, s.curve );
					s.curve = curve;
					spline_modified();
				}
				bool bClosed = s.closed != 0;
				if ( ImGui::Checkbox( "Closed Loop##splineclosed", &bClosed ) && s.nodes.size() > 2 )
				{
					s.closed = bClosed ? 1 : 0;
					spline_modified();
				}
				spline_row( "Pieces" );
				ImGui::SliderInt( "##splinepieces", &g_iSplinePieces, 2, 8 );
				if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "How many pieces Subdivide All splits each segment into" );
				if ( ImGui::StyleButton( "Subdivide All##splinesubdivide", ImVec2( w * 0.45f, 0 ) ) )
				{
					for ( int seg = spline_segments( s ) - 1; seg >= 0; seg-- ) spline_subdividesegment( g_iSplineSelected, seg, g_iSplinePieces );
					g_iSplineNodeSelected = -1;
					g_iSplineSegSelected = -1;
				}
				if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Split every segment of the spline" );
				ImGui::SameLine();
				if ( ImGui::StyleButton( "Reverse##splinereverse", ImVec2( w * 0.45f, 0 ) ) )
				{
					spline_reverse( s );
					g_iSplineNodeSelected = -1;
					g_iSplineSegSelected = -1;
					spline_modified();
				}
				const char* kinds[] = { "Line only", "Road", "River", "Fill Block", "Paved Area" };
				const bool bOfferRiver = SPLINE_OFFER_RIVERS || s.kind == SPLINE_KIND_RIVER;
				spline_row( "Type" );
				const bool bPavedArea = s.kind == SPLINE_KIND_ROAD && s.road.paveFill && !s.road.carriageway;
				int kind = bPavedArea ? 4 : s.kind;
				bool bKindPicked = false;
				if ( ImGui::BeginCombo( "##splinekind", kinds[ kind ] ) )
				{
					for ( int k = 0; k < 5; k++ )
					{
						if ( k == SPLINE_KIND_RIVER && !bOfferRiver ) continue;
						if ( ImGui::Selectable( kinds[k], k == kind ) && k != kind ) { kind = k; bKindPicked = true; }
					}
					ImGui::EndCombo();
				}
				if ( bKindPicked )
				{
					// a Paved Area is a closed road with no carriageway and its inside paved
					s.kind = kind == 4 ? SPLINE_KIND_ROAD : kind;
					if ( kind == 4 )
					{
						s.road.carriageway = 0;
						s.road.paveFill = 1;
						if ( !s.road.paveSides ) s.road.paveSides = SPLINE_PAVE_LEFT | SPLINE_PAVE_RIGHT;
						if ( s.nodes.size() > 2 ) s.closed = 1;
					}
					else if ( bPavedArea ) { s.road.carriageway = 1; s.road.paveFill = 0; }
					s.preset[0] = 0;
					spline_modified();
				}
				if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Fill Block: a point inside a block closed in by roads with pavements; their pavements are carried on over the whole block.\nPaved Area: a closed loop paved inside, with a kerb round its edge and no road (its pavement's settings below)." );
				if ( s.kind == SPLINE_KIND_FILL )
				{
					const sSplineFill* pFill = nullptr;
					for ( const sSplineFill& f : g_SplineFills ) if ( f.si == g_iSplineSelected ) pFill = &f;
					if ( s.nodes.empty() ) ImGui::TextWrapped( "%s", "Click inside a block closed in by roads with pavements." );
					else if ( !pFill ) ImGui::TextWrapped( "%s", "Not made yet (a moment after the roads settle)." );
					else if ( pFill->bOpen || pFill->cells == 0 ) ImGui::TextWrapped( "%s", "Its point is on a road, or the roads round it don't close a block: nothing is filled." );
					else ImGui::TextWrapped( "Fills %.0f m by %.0f m (%d cells); it follows the roads round it.", (pFill->bounds[2] - pFill->bounds[0]) / SPLINE_UNITS_PER_M, (pFill->bounds[3] - pFill->bounds[1]) / SPLINE_UNITS_PER_M, pFill->cells );
					if ( spline_rowfillpaving( s, g_iSplineSelected ) ) spline_modified();
				}
				if ( s.kind == SPLINE_KIND_ROAD || s.kind == SPLINE_KIND_RIVER ) spline_rowpreset( s );
			}

			if ( bDesignOpen && s.kind == SPLINE_KIND_ROAD )
			{
				sSplineRoad& r = s.road;
				bool bChanged = false;
				if ( spline_rowgroup( "Shape##splineroadshape" ) )
				{
					const char* carriages[] = { "None (kerbs only)", "Road" };
					spline_row( "Carriageway" );
					bChanged |= ImGui::Combo( "##splinecarriageway", &r.carriageway, carriages, 2 );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "None: no road is baked, painted or marked; the line is a kerb, with its pavements and layers on the sides set (a path's or a plaza's edge)" );
					if ( r.carriageway ) bChanged |= spline_rowmetres( "Width", "##splineroadwidth", &r.width, 2.0f, 40.0f );
					bChanged |= spline_rowmetres( "Shoulders", "##splineroadshoulder", &r.shoulder, 0.0f, 30.0f );
					bChanged |= spline_rowmetres( "Smoothing", "##splineroadsmoothing", &r.smoothing, 0.0f, 200.0f, "%.0f m" );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The road's height is averaged over this length, so it rides over bumps" );
					spline_row( "Max Grade" );
					bChanged |= ImGui::SliderFloat( "##splineroadgrade", &r.maxGrade, 1.0f, 40.0f, "%.0f %%" );
					ImGui::SetCursorPosX( fRowLabelX );
					ImGui::Checkbox( "Hold New Nodes' Height##splineholdnew", &g_bSplineHoldNewNodes );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Nodes you add to a road from now on hold the height where you place them (each node's Hold Height),\nso the road goes through each at that height and the terrain is sculpted to meet it" );
					bChanged |= spline_rowmetres( "Crown", "##splineroadcrown", &r.crown, 0.0f, 0.5f, "%.2f m" );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "How far the centre stands above the edges, so the road sheds water" );
				}
				if ( spline_rowgroup( "Surface##splineroadsurface" ) )
				{
					spline_rowtexture( "Road Texture", "##splineroadtexture", &r.material, w );
					spline_rowtexture( "Shoulder Texture", "##splineroadedgetexture", &r.edgeMaterial, w );
					bChanged |= spline_rowmetres( "Clear Grass", "##splineroadgrass", &r.grassMargin, 0.0f, 20.0f );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Grass is cleared this far past the edge of the road" );
					bChanged |= spline_rowmetres( "Clear Trees", "##splineroadtrees", &r.treeMargin, 0.0f, 30.0f );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Trees are hidden this far past the edge of the road" );
				}
				if ( spline_rowgroup( "Markings##splineroadmarkings" ) )
				{
					// the painted lines, drawn into the terrain (no Apply needed)
					const char* centres[] = { "None", "Dashed", "Solid", "Double Solid", "Solid and Dashed" };
					const char* colours[] = { "White", "Yellow" };
					spline_row( "Centre Line" );
					bChanged |= ImGui::Combo( "##splinemarkcentre", &r.markCentre, centres, 5 );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The painted line down the middle. Solid and Dashed: solid on the left as seen from the first node, dashed on the right (overtaking from the right only)" );
					if ( r.markCentre != SPLINE_MARK_NONE )
					{
						spline_row( "Centre Colour" );
						bChanged |= ImGui::Combo( "##splinemarkcentrecolour", &r.markCentreYellow, colours, 2 );
					}
					spline_row( "Lanes Each Way" );
					bChanged |= ImGui::SliderInt( "##splinemarklanes", &r.markLanes, 1, 4 );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Dashed lines between the lanes, the road's width split evenly between them" );
					bool bEdges = r.markEdges != 0;
					ImGui::SetCursorPosX( fRowFieldX );
					if ( ImGui::Checkbox( "Edge Lines##splinemarkedges", &bEdges ) ) { r.markEdges = bEdges ? 1 : 0; bChanged = true; }
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Solid lines along both edges of the road" );
					if ( r.markEdges )
					{
						spline_row( "Edge Colour" );
						bChanged |= ImGui::Combo( "##splinemarkedgecolour", &r.markEdgeYellow, colours, 2 );
						bChanged |= spline_rowmetres( "Edge Inset", "##splinemarkedgeinset", &r.markEdgeInset, 0.0f, 1.0f, "%.2f m" );
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The edge lines this far in from the edge of the road" );
						bChanged |= spline_rowmetres( "Edge Line Width", "##splinemarkedgewidth", &r.markEdgeWidth, 0.05f, 0.5f, "%.2f m" );
					}
					if ( r.markCentre != SPLINE_MARK_NONE || r.markLanes > 1 || r.markEdges )
					{
						if ( r.markCentre != SPLINE_MARK_NONE || r.markLanes > 1 ) bChanged |= spline_rowmetres( "Line Width", "##splinemarkwidth", &r.markLineWidth, 0.05f, 0.3f, "%.2f m" );
						bChanged |= spline_rowmetres( "Dash", "##splinemarkdash", &r.markDash, 0.5f, 12.0f );
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The length of a dash in a dashed line" );
						bChanged |= spline_rowmetres( "Gap", "##splinemarkgap", &r.markGap, 0.5f, 24.0f );
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The gap after each dash" );
						bChanged |= spline_rowmetres( "Solid on Bends", "##splinemarkbends", &r.markBendRadius, 0.0f, 500.0f, "%.0f m" );
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "A dashed centre line goes solid where the road bends tighter than this radius (and 15 m either side), with warning dashes before and after; 0 never" );
						bChanged |= spline_rowmetres( "Solid on Crests", "##splinemarkcrests", &r.markCrestSight, 0.0f, 400.0f, "%.0f m" );
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "A dashed centre line goes solid where a driver can't see this far ahead over a crest (an oncoming car, eye and roof 1.1 m up), with warning dashes before and after; 0 never" );
						spline_row( "Wear" );
						bChanged |= ImGui::SliderFloat( "##splinemarkwear", &r.markWear, 0.0f, 1.0f, "%.2f" );
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "0 fresh paint; higher wears the lines away in patches (old country roads)" );
						const char* junctions[] = { "Continue", "Stop", "Guide Dashes" };
						spline_row( "At Junctions" );
						bChanged |= ImGui::Combo( "##splinemarkjunctions", &r.markJunctions, junctions, 3 );
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Its lines where another road crosses or joins it: run on, stop, or cross as short guide dashes.\nAt a T junction only the edge line breaks across the side road's mouth; at a crossroads every line does.\nA road lower in the list always stops at the edge of one higher up." );
					}
					{
						// the asphalt itself: faded and cracked in patches, tar repairs, the gravel showing where it is worst
						bool bSame = r.wearSame != 0;
						spline_row( "Asphalt Wear" );
						if ( ImGui::Checkbox( "Same as lines##splineasphaltsame", &bSame ) )
						{
							if ( !bSame ) r.wearAsphalt = r.markWear;
							r.wearSame = bSame ? 1 : 0;
							bChanged = true;
						}
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Shown by the DX12 build. The road's surface worn as much as its lines' Wear; untick to set it on its own" );
						if ( !bSame )
						{
							spline_row( "" );
							bChanged |= ImGui::SliderFloat( "##splineasphaltwear", &r.wearAsphalt, 0.0f, 1.0f, "%.2f" );
							if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Shown by the DX12 build. 0 as painted; higher fades and cracks the asphalt in patches, with tar repairs, and shows the gravel under it where it is worst" );
						}
					}
				}
				if ( spline_rowgroup( "Pavement##splineroadpavement" ) )
				{
					// kerbed walks along its sides, built as meshes (no Apply needed for their look; their ground is baked flat)
					const char* sides[] = { "None", "Left", "Right", "Both" };
					spline_row( "Sides" );
					bChanged |= ImGui::Combo( "##splinepavesides", &r.paveSides, sides, 4 );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "A kerbed pavement along its left, right or both sides (as seen from its first node, as the layers' sides);\na segment can have its own (pick it by clicking the road's curve: Segment Pavement).\nWhere roads meet, pavements turn the corner on the Corner Radius and never overlap: two roads' pavements meet on a diagonal seam,\nand beside a road without one a pavement runs round the corner and stops." );
					if ( s.closed && s.nodes.size() > 2 )
					{
						bool bFill = r.paveFill != 0;
						spline_row( "Fill Inside" );
						if ( ImGui::Checkbox( "##splinepavefill", &bFill ) ) { r.paveFill = bFill ? 1 : 0; bChanged = true; }
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Pave the whole inside of the loop: its pavement on the inner side carried on to the middle (a Paved Area)" );
						if ( r.paveFill ) bChanged |= spline_rowfillpaving( s, g_iSplineSelected );
					}
					if ( r.paveSides || spline_pavesides( s ) )
					{
						bChanged |= spline_rowmetres( "Pavement Width", "##splinepavewidth", &r.paveWidth, 0.5f, 10.0f );
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "From the kerb out" );
						bChanged |= spline_rowmetres( "Kerb Offset", "##splinepaveinset", &r.paveInset, -3.0f, 3.0f, "%.2f m" );
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The kerb this far in from the road's edge, over its surface (or out from it if below 0, a strip of ground between)" );
						bChanged |= spline_rowmetres( "Kerb Height", "##splinepavekerb", &r.paveKerb, 0.0f, 0.4f, "%.2f m" );
						bChanged |= spline_rowmetres( "Corner Radius", "##splinepaveradius", &r.paveRadius, 0.0f, 20.0f );
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Where another road joins or crosses it, the kerb turns the corner on this radius" );
						bChanged |= spline_rowtile( r, false );
						bChanged |= spline_rowpavewear( r, false );
					}
				}
				if ( bChanged ) spline_modified();
				spline_rowbake( s, &r.autoApply, "Road", w );
			}
			else if ( bDesignOpen && s.kind == SPLINE_KIND_RIVER )
			{
				sSplineRiver& v = s.river;
				bool bChanged = false;
				if ( spline_rowgroup( "Channel##splineriverchannel" ) )
				{
					bChanged |= spline_rowmetres( "Bed Width", "##splineriverbed", &v.bedWidth, 1.0f, 80.0f );
					bChanged |= spline_rowmetres( "Depth", "##splineriverdepth", &v.depth, 0.5f, 30.0f );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "How far the bed lies below the averaged ground" );
					bChanged |= spline_rowmetres( "Banks", "##splineriverbanks", &v.banks, 0.0f, 50.0f );
					bChanged |= spline_rowmetres( "Smoothing", "##splineriversmoothing", &v.smoothing, 0.0f, 200.0f, "%.0f m" );
					bool bDownhill = v.downhill != 0;
					ImGui::SetCursorPosX( fRowFieldX );
					if ( ImGui::Checkbox( "Downhill Only##splineriverdownhill", &bDownhill ) ) { v.downhill = bDownhill ? 1 : 0; bChanged = true; }
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The bed never rises from the first node to the last: draw from the source to the mouth" );
				}
				if ( spline_rowgroup( "Surface##splineriversurface" ) )
				{
					spline_rowtexture( "Bed Texture", "##splineriverbedtexture", &v.bedMaterial, w );
					spline_rowtexture( "Bank Texture", "##splineriverbanktexture", &v.bankMaterial, w );
					bChanged |= spline_rowmetres( "Clear Grass", "##splinerivergrass", &v.grassMargin, 0.0f, 30.0f );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Grass is cleared this far past the edge of the bed" );
					bChanged |= spline_rowmetres( "Clear Trees", "##splinerivertrees", &v.treeMargin, 0.0f, 30.0f );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Trees are hidden this far past the edge of the bed" );
				}
				if ( spline_rowgroup( "Water##splineriverwater" ) )
				{
					bChanged |= spline_rowmetres( "Water Depth", "##splineriverwaterdepth", &v.waterDepth, 0.0f, std::max( 0.5f, v.depth / SPLINE_UNITS_PER_M ) );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "How deep the river's water is above its bed (0: a dry channel)" );
					bChanged |= spline_rowmetres( "Wade Depth", "##splineriverwadedepth", &v.wadeDepth, 0.0f, 2.0f );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Characters walk through the river where its water is no deeper than this (the navmesh, for paths): a shallow river is crossed, a deep one only along its edges; 0 none of it" );
					bool bRaise = v.raiseBanks != 0;
					ImGui::SetCursorPosX( fRowFieldX );
					if ( ImGui::Checkbox( "Raise Low Banks##splineriverraise", &bRaise ) ) { v.raiseBanks = bRaise ? 1 : 0; bChanged = true; }
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Where the ground beside the river is lower than its water (a dip it crosses, a shallow bank), raise a bank to hold the water; off, the water is lowered or left out there" );
					spline_row( "Rapids" );
					bChanged |= ImGui::SliderFloat( "##splineriverrapids", &v.rapids, 0.0f, 2.0f, "%.2f" );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "White water where the river's slope changes sharply (the top and the foot of a steep run), and a little along a steep run; 0 none" );
					spline_row( "Bank Foam" );
					bChanged |= ImGui::SliderFloat( "##splineriverbankfoam", &v.foam, 0.0f, 1.0f, "%.2f" );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Broken foam where the water meets the banks; 0 none" );
					bool bCalm = v.calmEnd != 0;
					ImGui::SetCursorPosX( fRowFieldX );
					if ( ImGui::Checkbox( "Calm River End##splinerivercalm", &bCalm ) ) { v.calmEnd = bCalm ? 1 : 0; bChanged = true; }
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The rapids fade out over the last 40 m before the river's last node (into a lake); they always fade before the sea" );
					spline_row( "Steep Flow Speed" );
					bChanged |= ImGui::SliderFloat( "##splineriversteepflow", &v.steepFlow, 0.0f, 4.0f, "%.2f" );
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "How much faster the water runs where the river is steep; 0 the same everywhere" );
					bool bMainLook = v.mainLook != 0;
					ImGui::SetCursorPosX( fRowFieldX );
					if ( ImGui::Checkbox( "Use the Main Water's Look##splinerivermainlook", &bMainLook ) )
					{
						if ( !bMainLook )
						{
							// start from the main water's look
							WickedCallWaterLook look = spline_waterlook( v );
							v.colour[0] = look.r; v.colour[1] = look.g; v.colour[2] = look.b;
							v.clarity = 1.0f - look.fogMinAmount; v.seeDepth = look.fogMax;
							v.flow = look.speed; v.waves = look.distortion; v.foam = 1.0f; v.ripples = 1.0f;
						}
						v.mainLook = bMainLook ? 1 : 0;
						bChanged = true;
					}
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The river's water takes its colour, flow and waves from the main water; untick to set them here" );
					if ( !v.mainLook )
					{
						spline_row( "Water Colour" );
						bChanged |= ImGui::ColorEdit3( "##splineriverwatercolour", v.colour, ImGuiColorEditFlags_NoInputs );
						spline_row( "Clarity" );
						bChanged |= ImGui::SliderFloat( "##splineriverclarity", &v.clarity, 0.0f, 1.0f, "%.2f" );
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "How much of the river bed shows through where the water is shallow" );
						bChanged |= spline_rowmetres( "See Depth", "##splineriverseedepth", &v.seeDepth, 0.5f, 400.0f, "%.1f m" );
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "How deep the water gets before its colour hides the bed" );
						spline_row( "Flow Speed" );
						bChanged |= ImGui::SliderFloat( "##splineriverflow", &v.flow, 0.0f, 4.0f, "%.2f" );
						spline_row( "Waves" );
						bChanged |= ImGui::SliderFloat( "##splineriverwaves", &v.waves, 0.0f, 4.0f, "%.2f" );
						spline_row( "Ripple Size" );
						bChanged |= ImGui::SliderFloat( "##splineriverripples", &v.ripples, 0.25f, 4.0f, "%.2f" );
					}
				}
				if ( spline_rowgroup( "Planting##splineriverplanting" ) )
				{
					// planting along the banks, baked with the river
					spline_row( "Bank Grass" );
					if ( ImGui::BeginCombo( "##splineriverbankgrass", v.plantGrass > 0 ? GGGrass::GGGrass_GetTextureShortName( 0, (uint32_t)(v.plantGrass - 1) ) : "None" ) )
					{
						if ( ImGui::Selectable( "None##bankgrassnone", v.plantGrass == 0 ) ) { v.plantGrass = 0; bChanged = true; }
						for ( uint32_t g = 0; g < GGGrass::GGGrass_GetNumSelectableTypes(); g++ )
						{
							char label[ 64 ];
							sprintf_s( label, 64, "%s##bankgrass%u", GGGrass::GGGrass_GetTextureShortName( 0, g ), g );
							if ( ImGui::Selectable( label, v.plantGrass == (int)g + 1 ) ) { v.plantGrass = (int)g + 1; bChanged = true; }
						}
						ImGui::EndCombo();
					}
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Grass planted along both banks (reeds at the water's edge), as the grass brush paints it; None leaves the banks as they are" );
					if ( v.plantGrass > 0 )
					{
						bChanged |= spline_rowmetres( "Grass From", "##splineriverbankgrassfrom", &v.plantGrassFrom, -10.0f, 20.0f );
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Where the band of grass starts, past the edge of the bed (below 0: into the shallows)" );
						bChanged |= spline_rowmetres( "Grass To", "##splineriverbankgrassto", &v.plantGrassTo, -5.0f, 40.0f );
						spline_row( "Grass Cover" );
						bChanged |= ImGui::SliderFloat( "##splineriverbankgrasscover", &v.plantGrassCover, 0.05f, 1.0f, "%.2f" );
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "How much of the band the grass covers, in patches" );
					}
					int treeTypes = 0;
					for ( uint32_t t = 0; t < 32; t++ ) treeTypes += ((v.plantTreeTypesLow >> t) & 1) + ((v.plantTreeTypesHigh >> t) & 1);
					spline_row( "Bank Trees" );
					if ( treeTypes ) ImGui::Text( "%d type%s", treeTypes, treeTypes == 1 ? "" : "s" );
					else ImGui::TextUnformatted( "None" );
					ImGui::SetCursorPosX( fRowFieldX );
					if ( ImGui::StyleButton( "Take the Tree Brush's Types##splineriverbanktrees", ImVec2( 0, 0 ) ) )
					{
						const uint64_t brush = GGTrees::ggtrees_global_params.paint_tree_bitfield;
						v.plantTreeTypesLow = (uint32_t)(brush & 0xFFFFFFFFu);
						v.plantTreeTypesHigh = (uint32_t)(brush >> 32);
						v.plantTreeScaleLow = GGTrees::ggtrees_global_params.paint_scale_random_low;
						v.plantTreeScaleHigh = GGTrees::ggtrees_global_params.paint_scale_random_high;
						bChanged = true;
					}
					if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "Trees along both banks of the types (and scales) picked in the tree brush (Trees, Paint) now" );
					if ( treeTypes )
					{
						ImGui::SameLine();
						if ( ImGui::StyleButton( "No Trees##splineriverbanktreesnone", ImVec2( 0, 0 ) ) ) { v.plantTreeTypesLow = v.plantTreeTypesHigh = 0; bChanged = true; }
						bChanged |= spline_rowmetres( "Tree Spacing", "##splineriverbanktreespacing", &v.plantTreeSpacing, 2.0f, 60.0f );
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "About how far apart the trees are along each bank" );
						bChanged |= spline_rowmetres( "Trees From", "##splineriverbanktreesfrom", &v.plantTreeFrom, 0.0f, 30.0f );
						if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", "The trees stand at random between these distances past the edge of the bed (none in the water)" );
						bChanged |= spline_rowmetres( "Trees To", "##splineriverbanktreesto", &v.plantTreeTo, 0.5f, 60.0f );
					}
				}
				if ( bChanged ) spline_modified();
				spline_rowbake( s, &v.autoApply, "River", w );
				if ( s.wetFraction >= 0.0f && !s.baked.empty() )
				{
					ImGui::TextWrapped( "Sea: %.0f%% of the bed is below the level's water line (%.1f m).", s.wetFraction * 100.0f, t.terrain.waterliney_f / SPLINE_UNITS_PER_M );
					if ( s.waterEntity && s.waterLowered > 0.005f )
						ImGui::TextWrapped( "The water is lowered along %.0f%% of the river, where a bank is lower than the water: deepen the river or lower Water Depth.", s.waterLowered * 100.0f );
				}
			}
			if ( bDesignOpen ) ImGui::TreePop();
			if ( s.kind == SPLINE_KIND_ROAD || s.kind == SPLINE_KIND_RIVER ) spline_rowlayers( s, w );
			ImGui::TreePop();
		}
		ImGui::Indent( -10 );
	}

	if ( bSectionOpen )
	{
		// the terrain's own tools leave the mouse alone meanwhile, and the splines are shown
		GGTerrain::ggterrain_extra_params.edit_mode = GGTERRAIN_EDIT_NONE;
		GGTerrain::ggterrain_global_render_params2.flags2 &= ~GGTERRAIN_SHADER_FLAG2_SHOW_BRUSH_SIZE;
		if ( g_bSplineEditMode ) spline_draw();
	}
	if ( g_bSplineEditMode )
	{
		if ( bDrawing && ImGui::IsKeyPressed( ImGui::GetKeyIndex( ImGuiKey_Escape ) ) ) { bDrawing = false; g_iSplineNodeSelected = -1; }
		spline_mouse();
	}
	else
	{
		iDragSpline = iDragNode = -1;
		iDragHandle = 0;
		bConnectMode = false;
		bDrawing = false;
	}

	spline_bakechanged();
	spline_updatewater();
	spline_placechanged();
	spline_undocommit();
}

//
// map.spl
//

void spline_deleteall( void )
{
	for ( sSpline& s : g_Splines ) if ( s.waterEntity ) WickedCall_DeleteWaterSurface( s.waterEntity );
	g_RiverWater.clear();
	g_Splines.clear();
	g_iSplineSelected = -1;
	g_iSplineNodeSelected = -1;
	g_iSplineNextID = 1;
	g_iSplineNextJunction = 1;
	iDragSpline = iDragNode = -1;
	iDragHandle = 0;
	bConnectMode = false;
	// a new or loaded level: the steps on the undo list are another level's
	g_iSplineUndoGeneration++;
	g_bSplineUndoBaseSet = false;
	g_SplineUndoBase.clear();
	g_SplineForceBake.clear();
	g_SplineMarkings.clear();
	g_SplineMarkingsApplied = g_SplineMarkingsPending = 0;
	GGTerrain::GGTerrain_SetMarkings( nullptr, 0 );
	spline_deletepavements();
	GGTerrain::GGTerrain_DetailClear();
}

void spline_savedata( void )
{
	char pPath[ MAX_PATH ];
	// GG: and the fine sculpted ground (GGTerrainDetail.h)
	strcpy_s( pPath, MAX_PATH, (g.mysystem.levelBankTestMap_s + "detail.hgt").Get() );
	GG_GetRealPath( pPath, 1 );
	if ( FileExist( pPath ) == 1 ) DeleteAFile( pPath );
	GGTerrain::GGTerrain_DetailSave( pPath );
	strcpy_s( pPath, MAX_PATH, (g.mysystem.levelBankTestMap_s + "map.spl").Get() );
	GG_GetRealPath( pPath, 1 );
	if ( FileExist( pPath ) == 1 ) DeleteAFile( pPath );
	if ( g_Splines.empty() ) return;
	FILE* fp = NULL;
	if ( fopen_s( &fp, pPath, "wb" ) != 0 || !fp ) return;
	const uint32_t header[3] = { SPLINE_FILE_MAGIC, SPLINE_FILE_VERSION, (uint32_t)g_Splines.size() };
	fwrite( header, sizeof(header), 1, fp );
	std::vector<uint8_t> record;
	auto put = [&record]( const void* p, size_t bytes ) { const uint8_t* b = (const uint8_t*)p; record.insert( record.end(), b, b + bytes ); };
	for ( const sSpline& s : g_Splines )
	{
		record.clear();
		const int32_t values[4] = { s.id, s.kind, s.curve, s.closed };
		put( values, sizeof(values) );
		put( s.name, 64 );
		const uint32_t nodeCount = (uint32_t)s.nodes.size();
		put( &nodeCount, sizeof(nodeCount) );
		for ( const sSplineNode& node : s.nodes )
		{
			const float f[7] = { node.x, node.y, node.z, node.inX, node.inZ, node.outX, node.outZ };
			const int32_t i[2] = { node.flags, node.junction };
			put( f, sizeof(f) );
			put( i, sizeof(i) );
		}
		// version 2: the road's settings, and the bake
		const sSplineRoad& r = s.road;
		const float rf[7] = { r.width, r.shoulder, r.smoothing, r.maxGrade, r.crown, r.grassMargin, r.treeMargin };
		const int32_t ri[3] = { r.material, r.edgeMaterial, r.autoApply };
		put( rf, sizeof(rf) );
		put( ri, sizeof(ri) );
		put( &s.bakedSignature, sizeof(s.bakedSignature) );
		const uint32_t texels = (uint32_t)s.baked.size();
		put( &texels, sizeof(texels) );
		for ( const sSplineBakeTexel& b : s.baked )
		{
			const uint16_t xz[2] = { b.x, b.z };
			const uint8_t bytes[8] = { b.flags, b.typeBefore, b.typeAfter, b.matBefore, b.matAfter, b.grassBefore, b.grassAfter, 0 };
			const float heights[2] = { b.heightBefore, b.heightAfter };
			put( xz, sizeof(xz) );
			put( bytes, sizeof(bytes) );
			put( heights, sizeof(heights) );
		}
		const uint32_t trees = (uint32_t)s.bakedTrees.size();
		put( &trees, sizeof(trees) );
		for ( const sSplineBakeTree& tree : s.bakedTrees )
		{
			const float xz[2] = { tree.x, tree.z };
			put( &tree.id, sizeof(tree.id) );
			put( xz, sizeof(xz) );
			put( &tree.data, sizeof(tree.data) );
		}
		// version 3: the river's settings
		const sSplineRiver& v = s.river;
		const float vf[6] = { v.bedWidth, v.depth, v.banks, v.smoothing, v.grassMargin, v.treeMargin };
		const int32_t vi[4] = { v.bedMaterial, v.bankMaterial, v.downhill, v.autoApply };
		put( vf, sizeof(vf) );
		put( vi, sizeof(vi) );
		// version 4: the river's water
		const float wf[9] = { v.waterDepth, v.colour[0], v.colour[1], v.colour[2], v.clarity, v.flow, v.waves, v.foam, v.ripples };
		const int32_t wi[1] = { v.mainLook };
		put( wf, sizeof(wf) );
		put( wi, sizeof(wi) );
		// version 5: Raise Low Banks
		put( &v.raiseBanks, sizeof(v.raiseBanks) );
		// version 6: See Depth
		put( &v.seeDepth, sizeof(v.seeDepth) );
		// version 7: rapids
		const float rapids[2] = { v.rapids, v.steepFlow };
		put( rapids, sizeof(rapids) );
		// version 9: placement layers, what they placed, and for which layers and bake
		const uint32_t layerCount = (uint32_t)s.layers.size();
		put( &layerCount, sizeof(layerCount) );
		for ( const sSplineLayer& layer : s.layers )
		{
			put( layer.entity, 260 );
			const float lf[9] = { layer.spacing, layer.start, layer.offset, layer.turn, layer.height, layer.scaleMin, layer.scaleMax, layer.jitter, layer.minTurbulence };
			const int32_t li[3] = { layer.side, layer.facing, layer.enabled };
			put( lf, sizeof(lf) );
			put( li, sizeof(li) );
		}
		const uint32_t placedCount = (uint32_t)s.placed.size();
		put( &placedCount, sizeof(placedCount) );
		for ( const sSplinePlaced& placed : s.placed )
		{
			const int32_t pl = placed.layer;
			const float pf[3] = { placed.x, placed.y, placed.z };
			put( &pl, sizeof(pl) );
			put( pf, sizeof(pf) );
		}
		put( &s.placedSignature, sizeof(s.placedSignature) );
		// version 10: the layers' names, keep apart and freeze; Calm River End
		for ( const sSplineLayer& layer : s.layers )
		{
			put( layer.name, 64 );
			put( &layer.keepApart, sizeof(layer.keepApart) );
			put( &layer.frozen, sizeof(layer.frozen) );
		}
		put( &v.calmEnd, sizeof(v.calmEnd) );
		// version 11: Follow Slope
		for ( const sSplineLayer& layer : s.layers ) put( &layer.followSlope, sizeof(layer.followSlope) );
		// version 13: Jitter Across
		for ( const sSplineLayer& layer : s.layers ) put( &layer.jitterAcross, sizeof(layer.jitterAcross) );
		// version 14: the preset
		put( s.preset, 64 );
		put( &s.presetSignature, sizeof(s.presetSignature) );
		// version 15: each segment's curve
		for ( const sSplineNode& node : s.nodes ) put( &node.segCurve, sizeof(node.segCurve) );
		// version 16: Lay Flat
		for ( const sSplineLayer& layer : s.layers ) put( &layer.layFlat, sizeof(layer.layFlat) );
		// version 17: Wade Depth
		put( &v.wadeDepth, sizeof(v.wadeDepth) );
		// version 18: the road's markings, each segment's
		const float mf[7] = { r.markEdgeInset, r.markLineWidth, r.markEdgeWidth, r.markDash, r.markGap, r.markBendRadius, r.markWear };
		const int32_t mi[5] = { r.markCentre, r.markCentreYellow, r.markLanes, r.markEdges, r.markEdgeYellow };
		put( mf, sizeof(mf) );
		put( mi, sizeof(mi) );
		for ( const sSplineNode& node : s.nodes ) put( &node.segMark, sizeof(node.segMark) );
		// version 19: lines at junctions
		put( &r.markJunctions, sizeof(r.markJunctions) );
		// version 20: Solid on Crests
		put( &r.markCrestSight, sizeof(r.markCrestSight) );
		// version 21: a river's bank planting, and the trees its bake planted
		const float pf[6] = { v.plantGrassFrom, v.plantGrassTo, v.plantGrassCover, v.plantTreeSpacing, v.plantTreeFrom, v.plantTreeTo };
		const int32_t pn[5] = { v.plantGrass, (int32_t)v.plantTreeTypesLow, (int32_t)v.plantTreeTypesHigh, v.plantTreeScaleLow, v.plantTreeScaleHigh };
		put( pf, sizeof(pf) );
		put( pn, sizeof(pn) );
		const uint32_t planted = (uint32_t)s.plantedTrees.size();
		put( &planted, sizeof(planted) );
		for ( const sSplineBakeTree& tree : s.plantedTrees )
		{
			const float xz[2] = { tree.x, tree.z };
			put( &tree.id, sizeof(tree.id) );
			put( xz, sizeof(xz) );
			put( &tree.data, sizeof(tree.data) );
		}
		// version 22: the road's pavements
		const int32_t paveSides = r.paveSides;
		const float pavef[4] = { r.paveWidth, r.paveKerb, r.paveRadius, r.paveTileSize };
		put( &paveSides, sizeof(paveSides) );
		put( pavef, sizeof(pavef) );
		put( r.paveTile, 260 );
		put( r.paveColour, 260 );
		put( r.paveNormal, 260 );
		put( r.paveSurface, 260 );
		// version 23: Kerb Offset, each segment's pavements
		put( &r.paveInset, sizeof(r.paveInset) );
		for ( const sSplineNode& node : s.nodes ) put( &node.segPave, sizeof(node.segPave) );
		// version 25: each placed entity's slot, and the slots left empty (their entity detached)
		for ( const sSplinePlaced& placed : s.placed )
		{
			const int32_t slot = placed.slot;
			put( &slot, sizeof(slot) );
		}
		const uint32_t skipCount = (uint32_t)s.skipped.size();
		put( &skipCount, sizeof(skipCount) );
		for ( const sSplineSkip& skip : s.skipped )
		{
			const int32_t sk[2] = { skip.layer, skip.slot };
			put( sk, sizeof(sk) );
		}
		// version 26: the carriageway (none: kerbs and pavements only), a closed road's inside paved
		put( &r.carriageway, sizeof(r.carriageway) );
		put( &r.paveFill, sizeof(r.paveFill) );
		// version 27: a fill's own paving (a Fill Block's, or a Paved Area's inside), for those only
		if ( s.kind == SPLINE_KIND_FILL || r.paveFill )
		{
			const int32_t fi[2] = { r.fillMode, r.fillGrid };
			const float ff[2] = { r.fillAngle, r.fillTileSize };
			put( fi, sizeof(fi) );
			put( ff, sizeof(ff) );
			put( r.fillTile, 260 );
			put( r.fillColour, 260 );
			put( r.fillNormal, 260 );
			put( r.fillSurface, 260 );
		}
		// version 28: the asphalt's wear
		put( &r.wearSame, sizeof(r.wearSame) );
		put( &r.wearAsphalt, sizeof(r.wearAsphalt) );
		// version 29: the paving's wear, moss and relief
		put( &r.wearPave, sizeof(r.wearPave) );
		put( &r.mossPave, sizeof(r.mossPave) );
		put( &r.reliefPave, sizeof(r.reliefPave) );
		// version 30: its kerb stones' kind and width
		put( r.kerbKind, 64 );
		put( &r.kerbStoneWidth, sizeof(r.kerbStoneWidth) );
		const uint32_t bytes = (uint32_t)record.size();
		fwrite( &bytes, sizeof(bytes), 1, fp );
		if ( bytes ) fwrite( record.data(), bytes, 1, fp );
	}
	fclose( fp );
}

// a level's map.spl read into a list of splines, nothing else changed; false when it can't be read
static bool spline_readfile( const char* pPath, std::vector<sSpline>& out, uint32_t* pVersion = nullptr )
{
	FILE* fp = NULL;
	if ( fopen_s( &fp, pPath, "rb" ) != 0 || !fp ) return false;
	uint32_t header[3] = { 0, 0, 0 };
	if ( fread( header, sizeof(header), 1, fp ) != 1 || header[0] != SPLINE_FILE_MAGIC || header[1] < 1 )
	{
		fclose( fp );
		return false;
	}
	const uint32_t version = header[1];
	if ( pVersion ) *pVersion = version;
	std::vector<uint8_t> record;
	for ( uint32_t k = 0; k < header[2]; k++ )
	{
		uint32_t bytes = 0;
		if ( fread( &bytes, sizeof(bytes), 1, fp ) != 1 || bytes > 512u * 1024u * 1024u ) break;
		record.resize( bytes );
		if ( bytes && fread( record.data(), bytes, 1, fp ) != 1 ) break;
		size_t at = 0;
		auto get = [&record, &at]( void* p, size_t n ) { if ( at + n > record.size() ) return false; memcpy( p, record.data() + at, n ); at += n; return true; };

		sSpline s;
		int32_t values[4] = { 0, 0, 0, 0 };
		uint32_t nodeCount = 0;
		if ( !get( values, sizeof(values) ) || !get( s.name, 64 ) || !get( &nodeCount, sizeof(nodeCount) ) ) continue;
		s.name[ 63 ] = 0;
		s.id = values[0]; s.kind = values[1]; s.curve = values[2]; s.closed = values[3];
		bool bOK = true;
		for ( uint32_t n = 0; n < nodeCount && bOK; n++ )
		{
			float f[7];
			int32_t i[2];
			if ( !get( f, sizeof(f) ) || !get( i, sizeof(i) ) ) { bOK = false; break; }
			sSplineNode node;
			node.x = f[0]; node.y = f[1]; node.z = f[2]; node.inX = f[3]; node.inZ = f[4]; node.outX = f[5]; node.outZ = f[6];
			node.flags = i[0]; node.junction = i[1];
			s.nodes.push_back( node );
		}
		if ( !bOK ) continue;
		if ( version >= 2 )
		{
			float rf[7];
			int32_t ri[3];
			uint32_t texels = 0, trees = 0;
			if ( get( rf, sizeof(rf) ) && get( ri, sizeof(ri) ) && get( &s.bakedSignature, sizeof(s.bakedSignature) ) && get( &texels, sizeof(texels) ) )
			{
				sSplineRoad& r = s.road;
				r.width = rf[0]; r.shoulder = rf[1]; r.smoothing = rf[2]; r.maxGrade = rf[3]; r.crown = rf[4]; r.grassMargin = rf[5]; r.treeMargin = rf[6];
				r.material = ri[0]; r.edgeMaterial = ri[1]; r.autoApply = ri[2];
				s.baked.reserve( texels );
				for ( uint32_t t = 0; t < texels; t++ )
				{
					uint16_t xz[2];
					uint8_t b8[8];
					float heights[2];
					if ( !get( xz, sizeof(xz) ) || !get( b8, sizeof(b8) ) || !get( heights, sizeof(heights) ) ) break;
					sSplineBakeTexel b;
					b.x = xz[0]; b.z = xz[1];
					b.flags = b8[0]; b.typeBefore = b8[1]; b.typeAfter = b8[2]; b.matBefore = b8[3]; b.matAfter = b8[4]; b.grassBefore = b8[5]; b.grassAfter = b8[6];
					b.heightBefore = heights[0]; b.heightAfter = heights[1];
					s.baked.push_back( b );
				}
				if ( get( &trees, sizeof(trees) ) )
				{
					for ( uint32_t t = 0; t < trees; t++ )
					{
						sSplineBakeTree tree;
						float xz[2];
						if ( !get( &tree.id, sizeof(tree.id) ) || !get( xz, sizeof(xz) ) || !get( &tree.data, sizeof(tree.data) ) ) break;
						tree.x = xz[0]; tree.z = xz[1];
						s.bakedTrees.push_back( tree );
					}
				}
				float vf[6];
				int32_t vi[4];
				if ( version >= 3 && get( vf, sizeof(vf) ) && get( vi, sizeof(vi) ) )
				{
					sSplineRiver& v = s.river;
					v.bedWidth = vf[0]; v.depth = vf[1]; v.banks = vf[2]; v.smoothing = vf[3]; v.grassMargin = vf[4]; v.treeMargin = vf[5];
					v.bedMaterial = vi[0]; v.bankMaterial = vi[1]; v.downhill = vi[2]; v.autoApply = vi[3];
				}
				float wf[9];
				int32_t wi[1];
				if ( version >= 4 && get( wf, sizeof(wf) ) && get( wi, sizeof(wi) ) )
				{
					sSplineRiver& v = s.river;
					v.waterDepth = wf[0]; v.colour[0] = wf[1]; v.colour[1] = wf[2]; v.colour[2] = wf[3];
					v.clarity = wf[4]; v.flow = wf[5]; v.waves = wf[6]; v.foam = wf[7]; v.ripples = wf[8];
					v.mainLook = wi[0];
				}
				int32_t raise = 1;
				if ( version >= 5 && get( &raise, sizeof(raise) ) ) s.river.raiseBanks = raise;
				float seeDepth = 0;
				if ( version >= 6 && get( &seeDepth, sizeof(seeDepth) ) ) s.river.seeDepth = seeDepth;
				else if ( version < 6 ) s.river.clarity = 0.75f; // before version 6 clarity was the opacity
				float rapids[2];
				if ( version >= 7 && get( rapids, sizeof(rapids) ) ) { s.river.rapids = rapids[0]; s.river.steepFlow = rapids[1]; }
				if ( version < 8 ) s.river.foam = 0.3f; // before version 8 the foam was the Water Object's, and 1
				uint32_t layerCount = 0;
				if ( version >= 9 && get( &layerCount, sizeof(layerCount) ) && layerCount < 1000 )
				{
					for ( uint32_t li = 0; li < layerCount; li++ )
					{
						sSplineLayer layer;
						float lf[9];
						int32_t lv[3];
						if ( !get( layer.entity, 260 ) || !get( lf, sizeof(lf) ) || !get( lv, sizeof(lv) ) ) break;
						layer.entity[ 259 ] = 0;
						layer.spacing = lf[0]; layer.start = lf[1]; layer.offset = lf[2]; layer.turn = lf[3]; layer.height = lf[4];
						layer.scaleMin = lf[5]; layer.scaleMax = lf[6]; layer.jitter = lf[7]; layer.minTurbulence = lf[8];
						layer.jitterAcross = layer.jitter; // before version 13 one jitter moved it both ways
						layer.side = lv[0]; layer.facing = lv[1]; layer.enabled = lv[2];
						s.layers.push_back( layer );
					}
					uint32_t placedCount = 0;
					if ( get( &placedCount, sizeof(placedCount) ) && placedCount < 1000000 )
					{
						for ( uint32_t pi = 0; pi < placedCount; pi++ )
						{
							int32_t pl = 0;
							float pf[3];
							if ( !get( &pl, sizeof(pl) ) || !get( pf, sizeof(pf) ) ) break;
							sSplinePlaced placed;
							placed.layer = pl; placed.x = pf[0]; placed.y = pf[1]; placed.z = pf[2];
							s.placed.push_back( placed );
						}
					}
					get( &s.placedSignature, sizeof(s.placedSignature) );
					if ( version >= 10 )
					{
						for ( sSplineLayer& layer : s.layers )
						{
							if ( !get( layer.name, 64 ) || !get( &layer.keepApart, sizeof(layer.keepApart) ) || !get( &layer.frozen, sizeof(layer.frozen) ) ) break;
							layer.name[ 63 ] = 0;
						}
						get( &s.river.calmEnd, sizeof(s.river.calmEnd) );
						if ( version >= 11 )
						{
							for ( sSplineLayer& layer : s.layers ) if ( !get( &layer.followSlope, sizeof(layer.followSlope) ) ) break;
						}
						if ( version >= 13 )
						{
							for ( sSplineLayer& layer : s.layers ) if ( !get( &layer.jitterAcross, sizeof(layer.jitterAcross) ) ) break;
						}
						if ( version >= 14 && get( s.preset, 64 ) )
						{
							s.preset[ 63 ] = 0;
							get( &s.presetSignature, sizeof(s.presetSignature) );
						}
						if ( version >= 15 )
						{
							for ( sSplineNode& node : s.nodes ) if ( !get( &node.segCurve, sizeof(node.segCurve) ) ) break;
						}
						if ( version >= 16 )
						{
							for ( sSplineLayer& layer : s.layers ) if ( !get( &layer.layFlat, sizeof(layer.layFlat) ) ) break;
						}
						if ( version >= 17 ) get( &s.river.wadeDepth, sizeof(s.river.wadeDepth) );
						if ( version >= 18 )
						{
							float mf[7];
							int32_t mi[5];
							if ( get( mf, sizeof(mf) ) && get( mi, sizeof(mi) ) )
							{
								sSplineRoad& r = s.road;
								r.markEdgeInset = mf[0]; r.markLineWidth = mf[1]; r.markEdgeWidth = mf[2]; r.markDash = mf[3];
								r.markGap = mf[4]; r.markBendRadius = mf[5]; r.markWear = mf[6];
								r.markCentre = mi[0]; r.markCentreYellow = mi[1]; r.markLanes = mi[2]; r.markEdges = mi[3]; r.markEdgeYellow = mi[4];
								for ( sSplineNode& node : s.nodes ) if ( !get( &node.segMark, sizeof(node.segMark) ) ) break;
							}
						}
						if ( version >= 19 ) get( &s.road.markJunctions, sizeof(s.road.markJunctions) );
						if ( version >= 20 ) get( &s.road.markCrestSight, sizeof(s.road.markCrestSight) );
						float pf[6];
						int32_t pn[5];
						if ( version >= 21 && get( pf, sizeof(pf) ) && get( pn, sizeof(pn) ) )
						{
							sSplineRiver& v = s.river;
							v.plantGrassFrom = pf[0]; v.plantGrassTo = pf[1]; v.plantGrassCover = pf[2];
							v.plantTreeSpacing = pf[3]; v.plantTreeFrom = pf[4]; v.plantTreeTo = pf[5];
							v.plantGrass = pn[0]; v.plantTreeTypesLow = (uint32_t)pn[1]; v.plantTreeTypesHigh = (uint32_t)pn[2];
							v.plantTreeScaleLow = pn[3]; v.plantTreeScaleHigh = pn[4];
							uint32_t planted = 0;
							if ( get( &planted, sizeof(planted) ) )
							{
								for ( uint32_t t = 0; t < planted; t++ )
								{
									sSplineBakeTree tree;
									float xz[2];
									if ( !get( &tree.id, sizeof(tree.id) ) || !get( xz, sizeof(xz) ) || !get( &tree.data, sizeof(tree.data) ) ) break;
									tree.x = xz[0]; tree.z = xz[1];
									s.plantedTrees.push_back( tree );
								}
							}
						}
						if ( version >= 22 )
						{
							int32_t paveSides = 0;
							float pavef[4];
							sSplineRoad& r = s.road;
							if ( get( &paveSides, sizeof(paveSides) ) && get( pavef, sizeof(pavef) ) && get( r.paveTile, 260 ) && get( r.paveColour, 260 ) && get( r.paveNormal, 260 ) && get( r.paveSurface, 260 ) )
							{
								r.paveSides = paveSides;
								r.paveWidth = pavef[0]; r.paveKerb = pavef[1]; r.paveRadius = pavef[2]; r.paveTileSize = pavef[3];
								r.paveTile[ 259 ] = r.paveColour[ 259 ] = r.paveNormal[ 259 ] = r.paveSurface[ 259 ] = 0;
							}
						}
						if ( version >= 23 && get( &s.road.paveInset, sizeof(s.road.paveInset) ) )
						{
							for ( sSplineNode& node : s.nodes ) if ( !get( &node.segPave, sizeof(node.segPave) ) ) break;
						}
						if ( version >= 25 )
						{
							for ( sSplinePlaced& placed : s.placed )
							{
								int32_t slot = -1;
								if ( !get( &slot, sizeof(slot) ) ) break;
								placed.slot = slot;
							}
							uint32_t skipCount = 0;
							if ( get( &skipCount, sizeof(skipCount) ) && skipCount < 1000000 )
							{
								for ( uint32_t k = 0; k < skipCount; k++ )
								{
									int32_t sk[2];
									if ( !get( sk, sizeof(sk) ) ) break;
									sSplineSkip skip;
									skip.layer = sk[0];
									skip.slot = sk[1];
									s.skipped.push_back( skip );
								}
							}
						}
						if ( version >= 26 && get( &s.road.carriageway, sizeof(s.road.carriageway) ) ) get( &s.road.paveFill, sizeof(s.road.paveFill) );
						if ( version >= 27 && (s.kind == SPLINE_KIND_FILL || s.road.paveFill) )
						{
							sSplineRoad& fr = s.road;
							int32_t fi[2] = { 0, 0 };
							float ff[2] = { 0, 0 };
							if ( get( fi, sizeof(fi) ) && get( ff, sizeof(ff) ) && get( fr.fillTile, 260 ) && get( fr.fillColour, 260 ) && get( fr.fillNormal, 260 ) && get( fr.fillSurface, 260 ) )
							{
								fr.fillMode = std::min( (int)SPLINE_FILLMODE_BLOCK, std::max( 0, (int)fi[0] ) );
								fr.fillGrid = std::min( (int)SPLINE_FILLGRID_ANGLE, std::max( 0, (int)fi[1] ) );
								fr.fillAngle = ff[0] == ff[0] ? ff[0] : 0.0f;
								fr.fillTileSize = ff[1] >= 1.0f ? ff[1] : 39.37f;
								fr.fillTile[ 259 ] = fr.fillColour[ 259 ] = fr.fillNormal[ 259 ] = fr.fillSurface[ 259 ] = 0;
							}
						}
						// before version 28 a road's asphalt was as painted, however worn its lines
						s.road.wearSame = 0;
						if ( version >= 28 && get( &s.road.wearSame, sizeof(s.road.wearSame) ) ) get( &s.road.wearAsphalt, sizeof(s.road.wearAsphalt) );
						// before version 29 its paving had no wear of its own: it takes a new road's
						if ( version >= 29 && get( &s.road.wearPave, sizeof(s.road.wearPave) ) && get( &s.road.mossPave, sizeof(s.road.mossPave) ) ) get( &s.road.reliefPave, sizeof(s.road.reliefPave) );
						if ( version >= 30 && get( s.road.kerbKind, 64 ) )
						{
							s.road.kerbKind[ 63 ] = 0;
							get( &s.road.kerbStoneWidth, sizeof(s.road.kerbStoneWidth) );
						}
						if ( version < 30 && s.preset[0] && s.presetSignature == spline_presetsignature( s, version < 17 ? offsetof( sSplineRiver, wadeDepth ) : version < 21 ? offsetof( sSplineRiver, plantGrass ) : sizeof(sSplineRiver), version < 16 ? offsetof( sSplineLayer, layFlat ) : sizeof(sSplineLayer), version < 18 ? offsetof( sSplineRoad, markCentre ) : version < 19 ? offsetof( sSplineRoad, markJunctions ) : version < 20 ? offsetof( sSplineRoad, markCrestSight ) : version < 22 ? offsetof( sSplineRoad, paveSides ) : version < 23 ? offsetof( sSplineRoad, paveInset ) : version < 26 ? offsetof( sSplineRoad, carriageway ) : version < 27 ? offsetof( sSplineRoad, fillMode ) : version < 28 ? offsetof( sSplineRoad, wearSame ) : version < 29 ? offsetof( sSplineRoad, wearPave ) : offsetof( sSplineRoad, kerbKind ) ) )
						{
							// still as its preset set it, by the settings that file had: so too by today's (Lay Flat, Wade
							// Depth, the road's markings, lines at junctions, Solid on Crests, bank planting, pavements and
							// a fill's own paving, asphalt and paving wear, kerb stones added since), so it doesn't show as edited
							s.presetSignature = spline_presetsignature( s );
						}
						if ( version < 12 )
						{
							// versions 10 and 11 named a road's new layer <road>_streetlight: that layer takes its entity's name now
							char oldName[ 64 ];
							int j = 0;
							for ( const char* p = s.name; *p && j < 40; p++ ) oldName[ j++ ] = isalnum( (unsigned char)*p ) ? *p : '_';
							oldName[ j ] = 0;
							strcat_s( oldName, 64, "_streetlight" );
							for ( sSplineLayer& layer : s.layers ) if ( _stricmp( layer.name, oldName ) == 0 ) layer.name[0] = 0;
						}
					}
					else
					{
						// before version 10 a road's layers keep apart as a new one does, a river's not
						for ( sSplineLayer& layer : s.layers ) layer.keepApart = s.kind == SPLINE_KIND_ROAD ? 600.0f : 0.0f;
					}
				}
			}
		}
		else
		{
			// before version 2 nothing was baked: a spline as it was saved needs no bake
			s.bakedSignature = spline_signature( s );
		}
		out.push_back( s );
	}
	fclose( fp );
	return true;
}

void spline_loaddata( void )
{
	spline_deleteall();
	if ( ImGui::GetCurrentContext() ) g_iSplineLoadFrame = ImGui::GetFrameCount();
	char pPath[ MAX_PATH ];
	strcpy_s( pPath, MAX_PATH, (g.mysystem.levelBankTestMap_s + "detail.hgt").Get() );
	GG_GetRealPath( pPath, 0 );
	GGTerrain::GGTerrain_DetailLoad( pPath );
	strcpy_s( pPath, MAX_PATH, (g.mysystem.levelBankTestMap_s + "map.spl").Get() );
	GG_GetRealPath( pPath, 0 );
	uint32_t version = 0;
	g_bSplineLoadedOK = false;
	if ( !spline_readfile( pPath, g_Splines, &version ) ) return;
	g_bSplineLoadedOK = true;
	for ( sSpline& s : g_Splines )
	{
		// a level saved before version 25 knows its placed entities' places but not their slots (Detach from Road leaves a
		// slot empty): each spline places them again once the load settles, as they were, and takes away any of its own left
		// standing elsewhere (spline_unplace once found them only where they were put)
		if ( version < 25 && !s.placed.empty() ) s.placedSignature = 0;
		if ( s.id >= g_iSplineNextID ) g_iSplineNextID = s.id + 1;
		for ( const sSplineNode& node : s.nodes ) if ( node.junction >= g_iSplineNextJunction ) g_iSplineNextJunction = node.junction + 1;
		// a level saved before version 24 was baked without the ground out to the kerb (spline_bakekerbs): its paved roads
		// bake again once the load settles, with the roads joined to them; saved, it is version 24 and bakes no more for this
		if ( version < 24 && s.kind == SPLINE_KIND_ROAD && !s.baked.empty() && spline_pavesides( s ) ) g_SplineForceBake.insert( s.id );
	}
	spline_cleanjunctions();
	g_iSplineWaterWait = 60;
}

// the files a standalone game needs for the level being exported (its map.spl in the level bank): each paved road's
// textures, the normal and surface found beside the colour as the game finds them. The layers' entities are the level's
// own and go with it
void spline_addstandalonefiles( void )
{
	char pPath[ MAX_PATH ];
	strcpy_s( pPath, MAX_PATH, (g.mysystem.levelBankTestMap_s + "map.spl").Get() );
	GG_GetRealPath( pPath, 0 );
	std::vector<sSpline> splines;
	if ( !spline_readfile( pPath, splines ) ) return;
	for ( const sSpline& s : splines )
	{
		if ( s.kind != SPLINE_KIND_ROAD || !spline_pavesides( s ) ) continue;
		sSplineRoad textures = s.road;
		spline_pavebeside( textures );
		char* pFiles[3] = { textures.paveColour, textures.paveNormal, textures.paveSurface };
		// one picked outside a Files folder (the panel warns) has no place in the game's
		for ( char* pFile : pFiles ) if ( pFile[0] && !strchr( pFile, ':' ) ) addtocollection( pFile );
	}
}

//
// The automation harness (AutomationHarness.cpp)
//

static uint64_t spline_hashmap( const void* p, size_t bytes )
{
	return p ? spline_hashmix( 0xcbf29ce484222325ULL, p, bytes ) : 0;
}

// the splines and a hash of each map they bake into, and of the trees standing, so two builds' bakes can be compared
static void spline_harnessinfo( char* pOut, int outSize )
{
	int roads = 0, rivers = 0, lines = 0, nodes = 0, baked = 0, bakedTrees = 0, planted = 0, placed = 0, water = 0;
	for ( const sSpline& s : g_Splines )
	{
		if ( s.kind == SPLINE_KIND_ROAD ) roads++;
		else if ( s.kind == SPLINE_KIND_RIVER ) rivers++;
		else lines++;
		nodes += (int)s.nodes.size();
		baked += (int)s.baked.size();
		bakedTrees += (int)s.bakedTrees.size();
		planted += (int)s.plantedTrees.size();
		placed += (int)s.placed.size();
		if ( s.waterEntity ) water++;
	}
	const size_t n = (size_t)SPLINE_MAP_SIZE * SPLINE_MAP_SIZE;
	const uint64_t hHeight = spline_hashmap( GGTerrain::GGTerrain_GetHeightEditMap(), n * sizeof(float) );
	const uint64_t hType = spline_hashmap( GGTerrain::GGTerrain_GetHeightEditTypeMap(), n );
	const uint64_t hMaterial = spline_hashmap( GGTerrain::GGTerrain_GetMaterialMap(), n );
	const uint64_t hGrass = spline_hashmap( GGGrass::GGGrass_GetGrassMap(), n );
	const float E = GGTerrain::GGTerrain_GetEditableSize();
	std::vector<GGTrees::GGTreeSlot> trees;
	GGTrees::GGTrees_GetTreesInRect( -E, -E, E, E, trees );
	std::sort( trees.begin(), trees.end(), []( const GGTrees::GGTreeSlot& a, const GGTrees::GGTreeSlot& b ) { return a.id < b.id; } );
	uint64_t hTrees = 0xcbf29ce484222325ULL;
	for ( const GGTrees::GGTreeSlot& tree : trees )
	{
		hTrees = spline_hashmix( hTrees, &tree.id, sizeof(tree.id) );
		hTrees = spline_hashmix( hTrees, &tree.x, sizeof(tree.x) );
		hTrees = spline_hashmix( hTrees, &tree.z, sizeof(tree.z) );
		hTrees = spline_hashmix( hTrees, &tree.data, sizeof(tree.data) );
	}
	sprintf_s( pOut, outSize, "splines=%d roads=%d rivers=%d lines=%d nodes=%d baked=%d bakedtrees=%d planted=%d placed=%d water=%d edit=%d ready=%d height=%016llx type=%016llx material=%016llx grass=%016llx trees=%d/%016llx undopushed=%d undoperformed=%d undobase=%d",
		(int)g_Splines.size(), roads, rivers, lines, nodes, baked, bakedTrees, planted, placed, water, g_bSplineEditMode ? 1 : 0, GGTerrain::GGTerrain_IsReady() ? 1 : 0,
		(unsigned long long)hHeight, (unsigned long long)hType, (unsigned long long)hMaterial, (unsigned long long)hGrass, (int)trees.size(), (unsigned long long)hTrees, g_iSplineUndoPushes, g_iSplineUndoPerforms, g_bSplineUndoBaseSet ? 1 : 0 );
}

static bool spline_harnesswrite( const char* pPath, const void* p, size_t bytes )
{
	if ( !p ) return false;
	FILE* f = NULL;
	if ( fopen_s( &f, pPath, "wb" ) != 0 || !f ) return false;
	const bool bOK = fwrite( p, 1, bytes, f ) == bytes;
	fclose( f );
	return bOK;
}

// SPLINE_INFO: the splines and the maps' hashes; SPLINE_LIST: each spline, a line each; SPLINE_EDIT 1|0: the Terrain Tools shown with Roads and Rivers open and
// Edit Splines on (the splines drawn over the 3D view), or the section closed; SPLINE_UNBAKE: every spline's bake taken
// out of the maps (last first, as a bake does before it bakes again); SPLINE_REBAKE: every road and river baked again, as
// Apply on all of them; SPLINE_DUMPMAPS <path>: the four maps written raw to <path>.height (floats), .type, .material and
// .grass. Each answers SPLINE_INFO's values after it. SPLINE_GROUND x z [x z ...]: the ground's height at each point;
// SPLINE_ADDRIVER x z x z [x z ...]: a river through the points, baked on the next frame (a test); SPLINE_TESTGROUND,
// SPLINE_ADDROAD, SPLINE_MOVENODE and SPLINE_DELETE for the junction tests, SPLINE_COPYTEST, SPLINE_PLACE and
// SPLINE_ENTITY for a copied road entity, SPLINE_PROFILEMODE and SPLINE_DUMPBAKED for a profile A/B (each described where
// it is handled). Returns false for any other verb
bool spline_harness( const char* pCmd, const char* pArg, char* pResult, int resultSize )
{
	extern bool editor_hidefilters_harness( const char* pCmd, const char* pArg, char* pResult, int resultSize ); // GG: M-GridEditB_part17
	if ( editor_hidefilters_harness( pCmd, pArg, pResult, resultSize ) ) return true;
	char info[ 512 ];
	static int s_iTestParticleMarker = 0;
	if ( _stricmp( pCmd, "TEST_PARTICLEMARKER" ) == 0 )
	{
		// TEST_PARTICLEMARKER x z effect showatstart preview [height]: a Particles marker (_markers\Particles.fpe) placed as
		// the editor places one, a legacy effect (particlesbank\<effect>, looping) picked as its effect panel picks it, with
		// Show at start of level and Preview Particle Effect as given, its emitter made as the editor makes it (GameGuruRepo
		// #6456); answers the entity, which PARTICLE_STATE reads with no argument
		// [orphan] 1 makes its emitter again as a settings change can, the first left running with no entity owning it
		float x = 0, z = 0, height = 60; char effect[128] = ""; int showAtStart = 0, preview = 1, orphan = 0;
		if ( !pArg || sscanf_s( pArg, "%f %f %127s %d %d %f %d", &x, &z, effect, (unsigned)sizeof(effect), &showAtStart, &preview, &height, &orphan ) < 5 )
		{
			sprintf_s( pResult, resultSize, "ERROR: TEST_PARTICLEMARKER x z effect showatstart preview [height [orphan]]" );
			return true;
		}
		const float y = BT_GetGroundHeight( 0, x, z ) + height;
		const int e = spline_addelement( "_markers\\Particles.fpe", x, y, z, 0.0f, 100.0f );
		if ( e <= 0 )
		{
			sprintf_s( pResult, resultSize, "ERROR: TEST_PARTICLEMARKER could not place _markers\\Particles.fpe" );
			return true;
		}
		newparticletype& np = t.entityelement[ e ].eleprof.newparticle;
		if ( np.emitterid != -1 ) GPUParticles::gpup_deleteEffect( np.emitterid );
		np.emitterid = -1;
		np.emittername = cstr( "particlesbank\\" ) + effect;
		np.bParticle_Preview = preview != 0;
		np.bParticle_Show_At_Start = showAtStart != 0;
		np.bParticle_Looping_Animation = true;
		t.entityelement[ e ].eleprof.aimain_s = "markers\\particle.lua";
		extern void entity_updateparticleemitter( int e );
		entity_updateparticleemitter( e );
		if ( np.emitterid != -1 )
		{
			GPUParticles::gpup_setParticleScale( np.emitterid, np.bParticle_Size );
			GPUParticles::gpup_setEffectAnimationSpeed( np.emitterid, np.fParticle_Speed );
			GPUParticles::gpup_setEffectOpacity( np.emitterid, np.fParticle_Opacity );
		}
		int iOrphan = -1;
		if ( orphan && np.emitterid != -1 )
		{
			iOrphan = np.emitterid;
			np.emitterid = -1;
			entity_updateparticleemitter( e );
		}
		s_iTestParticleMarker = e;
		sprintf_s( pResult, resultSize, "OK: TEST_PARTICLEMARKER e=%d at %.0f,%.0f,%.0f emitter=%d active=%d showatstart=%d preview=%d orphan=%d", e, x, y, z,
			np.emitterid, GPUParticles::gpup_getEmitterActive( np.emitterid ), (int)np.bParticle_Show_At_Start, (int)np.bParticle_Preview, iOrphan );
		return true;
	}
	if ( _stricmp( pCmd, "PARTICLE_STATE" ) == 0 )
	{
		// PARTICLE_STATE [e]: a Particles marker's emitter (its id, -1 none), whether it spawns, whether it is drawn, and its
		// Show at start, Preview and activated; with no e the last TEST_PARTICLEMARKER
		int e = s_iTestParticleMarker;
		if ( pArg && pArg[0] ) e = atoi( pArg );
		if ( e <= 0 || e > g.entityelementlist )
		{
			sprintf_s( pResult, resultSize, "ERROR: PARTICLE_STATE no entity %d", e );
			return true;
		}
		const newparticletype& np = t.entityelement[ e ].eleprof.newparticle;
		extern bool bImGuiInTestGame;
		// and every loaded legacy effect: how many, how many spawning, how many spawning and drawn
		int iLoaded = 0, iSpawning = 0, iShowing = 0;
		for ( int iID = 0; iID < GPUParticles::gpup_getMaxEffects(); iID++ )
		{
			if ( GPUParticles::gpup_getEffectLoaded( iID ) == 0 ) continue;
			iLoaded++;
			if ( GPUParticles::gpup_getEmitterActive( iID ) == 1 )
			{
				iSpawning++;
				if ( GPUParticles::gpup_getEffectVisible( iID ) ) iShowing++;
			}
		}
		sprintf_s( pResult, resultSize, "OK: PARTICLE_STATE e=%d emitter=%d active=%d visible=%d showatstart=%d preview=%d activated=%d active_ent=%d ingame=%d effects=%d spawning=%d showing=%d",
			e, np.emitterid, GPUParticles::gpup_getEmitterActive( np.emitterid ),
			np.emitterid != -1 ? GPUParticles::gpup_getEffectVisible( np.emitterid ) : -1,
			(int)np.bParticle_Show_At_Start, (int)np.bParticle_Preview, t.entityelement[ e ].activated, t.entityelement[ e ].active, bImGuiInTestGame ? 1 : 0,
			iLoaded, iSpawning, iShowing );
		return true;
	}
	if ( _stricmp( pCmd, "SET_PARTICLETESTFIX" ) == 0 )
	{
		// SET_PARTICLETESTFIX [0|1]: a test game's start switches the editor's legacy particle effects off and hidden, then sets
		// each particle entity as the game wants it (1, the default), or starts as before (0), for a comparison
		extern bool g_bParticleTestGameFix;
		if ( pArg && (pArg[0] == '0' || pArg[0] == '1') ) g_bParticleTestGameFix = pArg[0] == '1';
		sprintf_s( pResult, resultSize, "OK: SET_PARTICLETESTFIX %d", g_bParticleTestGameFix ? 1 : 0 );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_INFO" ) == 0 )
	{
		spline_harnessinfo( info, sizeof(info) );
		sprintf_s( pResult, resultSize, "OK: %s", info );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_SCREEN" ) == 0 )
	{
		// SPLINE_SCREEN x y z: where a world point is on screen in the editor (ImGui's coordinates, as the spline overlay
		// draws it); y "g" for the ground there. For tests that click and drag in the 3D view
		float x = 0, z = 0, y = 0;
		char ys[ 32 ] = "";
		if ( !pArg || sscanf_s( pArg, "%f %31s %f", &x, ys, (unsigned)sizeof(ys), &z ) != 3 )
		{
			sprintf_s( pResult, resultSize, "FAIL: SPLINE_SCREEN x y|g z" );
			return true;
		}
		y = ( ys[0] == 'g' || ys[0] == 'G' ) ? spline_groundy( x, z ) + (float)atof( ys + 1 ) : (float)atof( ys );
		ImVec2 p;
		if ( !spline_project( x, y, z, &p ) ) sprintf_s( pResult, resultSize, "FAIL: SPLINE_SCREEN behind the camera" );
		else sprintf_s( pResult, resultSize, "OK: SPLINE_SCREEN %.0f %.0f (y %.0f)", p.x, p.y, y );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_TESTGROUND" ) == 0 )
	{
		// SPLINE_TESTGROUND flat x z radius y: the sculpt map within the radius set to replace at height y (a flat plain);
		// SPLINE_TESTGROUND patch x z radius dy: the ground within the radius raised by dy, replace or add as it is there.
		// For the junction tests; the terrain round it regenerates
		char mode[ 16 ] = "";
		float x = 0, z = 0, r = 0, v = 0;
		if ( !pArg || sscanf_s( pArg, "%15s %f %f %f %f", mode, (unsigned)sizeof(mode), &x, &z, &r, &v ) != 5 || r <= 0 )
		{
			sprintf_s( pResult, resultSize, "FAIL: SPLINE_TESTGROUND flat|patch x z radius y|dy" );
			return true;
		}
		float* pH = GGTerrain::GGTerrain_GetHeightEditMap();
		uint8_t* pT = GGTerrain::GGTerrain_GetHeightEditTypeMap();
		const float E = GGTerrain::GGTerrain_GetEditableSize();
		if ( !pH || !pT || E <= 0 )
		{
			sprintf_s( pResult, resultSize, "FAIL: SPLINE_TESTGROUND: no sculpt map" );
			return true;
		}
		const bool bFlat = _stricmp( mode, "flat" ) == 0;
		auto toTexel = [E]( float w ) { return (w / E * 0.5f + 0.5f) * SPLINE_MAP_SIZE; };
		const int x0 = std::max( 0, (int)floorf( toTexel( x - r ) ) ), x1 = std::min( SPLINE_MAP_SIZE - 1, (int)ceilf( toTexel( x + r ) ) );
		const int z0 = std::max( 0, (int)floorf( toTexel( z - r ) ) ), z1 = std::min( SPLINE_MAP_SIZE - 1, (int)ceilf( toTexel( z + r ) ) );
		int count = 0;
		for ( int iz = z0; iz <= z1; iz++ )
		{
			for ( int ix = x0; ix <= x1; ix++ )
			{
				const float wx = ((float)ix / SPLINE_MAP_SIZE * 2.0f - 1.0f) * E;
				const float wz = ((float)iz / SPLINE_MAP_SIZE * 2.0f - 1.0f) * E;
				if ( (wx - x) * (wx - x) + (wz - z) * (wz - z) > r * r ) continue;
				const uint32_t hIndex = (SPLINE_MAP_SIZE - 1 - iz) * SPLINE_MAP_SIZE + ix;
				if ( bFlat )
				{
					pH[ hIndex ] = GGTerrain::GGTerrain_HeightToEdit( v );
					pT[ hIndex ] = 1;
				}
				else if ( pT[ hIndex ] == 1 )
				{
					pH[ hIndex ] += GGTerrain::GGTerrain_HeightToEdit( spline_groundy( wx, wz ) + v ) - GGTerrain::GGTerrain_HeightToEdit( spline_groundy( wx, wz ) );
				}
				else
				{
					const float y = spline_groundy( wx, wz );
					pH[ hIndex ] += GGTerrain::GGTerrain_HeightToEdit( y + v ) - GGTerrain::GGTerrain_HeightToEdit( y );
				}
				count++;
			}
		}
		GGTerrain::GGTerrain_InvalidateRegion( x - r - 200, z - r - 200, x + r + 200, z + r + 200, GGTERRAIN_INVALIDATE_ALL );
		sprintf_s( pResult, resultSize, "OK: SPLINE_TESTGROUND %s: %d texels", bFlat ? "flat" : "patch", count );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_ADDROAD" ) == 0 )
	{
		// SPLINE_ADDROAD x z x z [x z ...]: a road through the points (nodes on the ground, smooth, the default road
		// settings), a node within 2 units of another spline's node joined to it as a junction; baked on the next editor
		// frame. For the junction tests
		std::vector<float> v;
		const char* p = pArg ? pArg : "";
		while ( *p && v.size() < 64 )
		{
			char* pEnd = nullptr;
			const float f = strtof( p, &pEnd );
			if ( pEnd == p ) break;
			v.push_back( f );
			p = pEnd;
		}
		if ( v.size() < 4 || (v.size() & 1) )
		{
			sprintf_s( pResult, resultSize, "FAIL: SPLINE_ADDROAD x z x z [x z ...]" );
			return true;
		}
		const int si = spline_new();
		int joins = 0;
		for ( size_t k = 0; k + 1 < v.size(); k += 2 )
		{
			sSplineNode node;
			node.x = v[ k ];
			node.z = v[ k + 1 ];
			node.y = spline_groundy( node.x, node.z );
			for ( int sj = 0; sj < si && !node.junction; sj++ )
			{
				for ( sSplineNode& other : g_Splines[ sj ].nodes )
				{
					if ( fabsf( other.x - node.x ) > 2.0f || fabsf( other.z - node.z ) > 2.0f ) continue;
					if ( !other.junction ) other.junction = g_iSplineNextJunction++;
					node.junction = other.junction;
					node.x = other.x; node.y = other.y; node.z = other.z;
					g_SplineForceBake.insert( g_Splines[ sj ].id );
					joins++;
					break;
				}
			}
			g_Splines[ si ].nodes.push_back( node );
		}
		g_Splines[ si ].kind = SPLINE_KIND_ROAD;
		g_SplineForceBake.insert( g_Splines[ si ].id );
		spline_modified();
		sprintf_s( pResult, resultSize, "OK: SPLINE_ADDROAD spline %d (%s), %d nodes, %d joined", si, g_Splines[ si ].name, (int)g_Splines[ si ].nodes.size(), joins );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_MOVENODE" ) == 0 || _stricmp( pCmd, "SPLINE_DELETE" ) == 0 )
	{
		// SPLINE_MOVENODE si ni x z: the node moved there (on the ground, with any junction it is part of) and baked again on
		// the next editor frame, as a drag does; SPLINE_DELETE si: the spline deleted, its bake taken out. For the tests
		int si = -1, ni = -1;
		float x = 0, z = 0;
		const bool bMove = _stricmp( pCmd, "SPLINE_MOVENODE" ) == 0;
		const int got = pArg ? sscanf_s( pArg, "%d %d %f %f", &si, &ni, &x, &z ) : 0;
		if ( si < 0 || si >= (int)g_Splines.size() || (bMove && (got != 4 || ni < 0 || ni >= (int)g_Splines[ si ].nodes.size())) )
		{
			sprintf_s( pResult, resultSize, "FAIL: %s", bMove ? "SPLINE_MOVENODE si ni x z" : "SPLINE_DELETE si" );
			return true;
		}
		if ( bMove )
		{
			spline_movenode( si, ni, x, spline_groundy( x, z ), z );
			g_SplineForceBake.insert( g_Splines[ si ].id );
			spline_modified();
			sprintf_s( pResult, resultSize, "OK: SPLINE_MOVENODE spline %d node %d to (%.0f, %.0f)", si, ni, x, z );
		}
		else
		{
			spline_deletespline( si );
			sprintf_s( pResult, resultSize, "OK: SPLINE_DELETE spline %d", si );
		}
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_GROUND" ) == 0 || _stricmp( pCmd, "SPLINE_GROUNDX" ) == 0 || _stricmp( pCmd, "SPLINE_ADDRIVER" ) == 0 )
	{
		// SPLINE_GROUND x z [x z ...]: the ground's height at each point as the tool reads it (spline_groundy: the terrain's
		// LOD chunks, coarse far from the camera); SPLINE_GROUNDX the same from the height data itself (the accurate read);
		// SPLINE_ADDRIVER x z x z [x z ...]: a river through
		// the points (nodes on the ground, smooth, the default river settings), baked on the next editor frame, for a test
		std::vector<float> v;
		const char* p = pArg ? pArg : "";
		while ( *p && v.size() < 64 )
		{
			char* pEnd = nullptr;
			const float f = strtof( p, &pEnd );
			if ( pEnd == p ) break;
			v.push_back( f );
			p = pEnd;
		}
		const bool bRiver = _stricmp( pCmd, "SPLINE_ADDRIVER" ) == 0;
		if ( v.size() < (bRiver ? 4u : 2u) || (v.size() & 1) )
		{
			sprintf_s( pResult, resultSize, "FAIL: %s x z %s[x z ...]", pCmd, bRiver ? "x z " : "" );
			return true;
		}
		int len = 0;
		int si = -1;
		if ( bRiver )
		{
			si = spline_new();
			sSpline& s = g_Splines[ si ];
			s.kind = SPLINE_KIND_RIVER;
			for ( size_t k = 0; k + 1 < v.size(); k += 2 )
			{
				sSplineNode node;
				node.x = v[ k ];
				node.z = v[ k + 1 ];
				node.y = spline_groundy( node.x, node.z );
				s.nodes.push_back( node );
			}
			g_SplineForceBake.insert( s.id );
			spline_modified();
			len = sprintf_s( pResult, resultSize, "OK: SPLINE_ADDRIVER spline %d (%s), %d nodes, ground", si, s.name, (int)s.nodes.size() );
		}
		else len = sprintf_s( pResult, resultSize, "OK: %s", _stricmp( pCmd, "SPLINE_GROUNDX" ) == 0 ? "SPLINE_GROUNDX" : "SPLINE_GROUND" );
		const bool bExact = _stricmp( pCmd, "SPLINE_GROUNDX" ) == 0;
		for ( size_t k = 0; k + 1 < v.size() && len > 0 && len < resultSize - 40; k += 2 )
		{
			float y = 0;
			if ( bExact ) GGTerrain::GGTerrain_GetHeight( v[ k ], v[ k + 1 ], &y, 1 );
			else y = spline_groundy( v[ k ], v[ k + 1 ] );
			const int n = sprintf_s( pResult + len, resultSize - len, " %.3f", y );
			if ( n <= 0 ) break;
			len += n;
		}
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_COPYTEST" ) == 0 )
	{
		// SPLINE_COPYTEST: the first entity a road's layer placed, copied as the editor's paste copies one (its eleprof, the
		// relationship data cleared, added as a clone 100 units along X); answers both indices and each one's tag. A rebuild
		// (SPLINE_REBAKE) then shows with SPLINE_ENTITY whether the road takes the copy away with its own
		int src = 0, owner = -1;
		for ( int e = 1; e <= g.entityelementlist && src == 0; e++ )
		{
			if ( t.entityelement[ e ].maintype == 0 || t.entityelement[ e ].eleprof.iObjectReserved1 != SPLINE_ENTITY_TAG ) continue;
			for ( int si = 0; si < (int)g_Splines.size(); si++ ) if ( spline_owns( g_Splines[ si ], e ) ) { src = e; owner = si; break; }
		}
		if ( src == 0 )
		{
			sprintf_s( pResult, resultSize, "FAIL: SPLINE_COPYTEST no entity a road placed" );
			return true;
		}
		const int storeGridEntity = t.gridentity;
		const entityeleproftype storeGridEleprof = t.grideleprof;
		t.gridentity = t.entityelement[ src ].bankindex;
		t.entid = t.gridentity;
		entity_fillgrideleproffromprofile();
		t.gridentitystaticmode = t.entityelement[ src ].staticflag;
		t.gridentityposx_f = t.entityelement[ src ].x + 100.0f; t.gridentityposy_f = t.entityelement[ src ].y; t.gridentityposz_f = t.entityelement[ src ].z;
		t.gridentityrotatex_f = t.entityelement[ src ].rx; t.gridentityrotatey_f = t.entityelement[ src ].ry; t.gridentityrotatez_f = t.entityelement[ src ].rz;
		t.gridentityrotatequatmode = 0;
		t.gridentityrotatequatx_f = 0; t.gridentityrotatequaty_f = 0; t.gridentityrotatequatz_f = 0; t.gridentityrotatequatw_f = 1;
		t.gridentityscalex_f = 100; t.gridentityscaley_f = 100; t.gridentityscalez_f = 100;
		t.gridentityoverwritemode = 0;
		t.gridentitypreferelementindex = 0;
		t.gridentityhasparent = 0;
		t.gridentityeditorfixed = 0;
		t.grideleprof = t.entityelement[ src ].eleprof;
		entity_cleargrideleprofrelationshipdata();
		t.grideleprof.newparticle.emitterid = -1;
		extern bool bNextObjectMustBeClone;
		extern bool bUpdateObjectList;
		bNextObjectMustBeClone = true;
		t.e = 0;
		entity_addentitytomap();
		bNextObjectMustBeClone = false;
		bUpdateObjectList = true;
		const int copy = t.e;
		t.gridentity = storeGridEntity;
		t.grideleprof = storeGridEleprof;
		const entityeleproftype& ps = t.entityelement[ src ].eleprof;
		const entityeleproftype& pc = t.entityelement[ copy ].eleprof;
		sprintf_s( pResult, resultSize, "OK: SPLINE_COPYTEST source %d (spline %d) tag %08X %d %d; copy %d tag %08X %d %d", src, owner,
			(unsigned)ps.iObjectReserved1, ps.iObjectReserved2, ps.iObjectReserved3, copy, (unsigned)pc.iObjectReserved1, pc.iObjectReserved2, pc.iObjectReserved3 );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_PLACE" ) == 0 )
	{
		// SPLINE_PLACE si: spline si's layers placed again now, as a change to them does (its own entities taken away first)
		const int si = pArg ? atoi( pArg ) : -1;
		if ( si < 0 || si >= (int)g_Splines.size() )
		{
			sprintf_s( pResult, resultSize, "FAIL: SPLINE_PLACE si (0 to %d)", (int)g_Splines.size() - 1 );
			return true;
		}
		spline_place( si );
		g_Splines[ si ].placedSignature = spline_layersignature( si );
		sprintf_s( pResult, resultSize, "OK: SPLINE_PLACE %d placed %d", si, (int)g_Splines[ si ].placed.size() );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_ADDFILL" ) == 0 )
	{
		// SPLINE_ADDFILL x z: a Fill Block at a point, baked and paved on the next editor frames
		float x = 0, z = 0;
		if ( !pArg || sscanf_s( pArg, "%f %f", &x, &z ) != 2 ) { sprintf_s( pResult, resultSize, "FAIL: SPLINE_ADDFILL x z" ); return true; }
		const int si = spline_new();
		sSpline& fill = g_Splines[ si ];
		fill.kind = SPLINE_KIND_FILL;
		sprintf_s( fill.name, 64, "Fill %d", fill.id );
		sSplineNode node;
		node.x = x; node.z = z; node.y = spline_groundy( x, z );
		fill.nodes.push_back( node );
		g_SplineForceBake.insert( fill.id );
		spline_modified();
		sprintf_s( pResult, resultSize, "OK: SPLINE_ADDFILL spline %d id %d", si, fill.id );
		return true;
	}
	// the fine sculpted ground (#294): state; at x z; offer 0|1; tick 0|1; brush <mode 1-6> x z radius amount level [times]; undo; redo; clear
	if ( _stricmp( pCmd, "DETAIL_TEST" ) == 0 )
	{
		char what[ 16 ] = "state";
		float a = 0, b = 0, c = 0, d = 0, e = 0;
		int mode = 0, times = 1;
		sscanf_s( pArg, "%15s", what, 16 );
		if ( _stricmp( what, "at" ) == 0 )
		{
			sscanf_s( pArg, "%*s %f %f", &a, &b );
			_snprintf( pResult, resultSize, "OK: DETAIL_TEST detail=%.3f ground=%.3f without=%.3f", GGTerrain::GGTerrain_DetailAt( a, b ), GGTerrain::GGTerrain_CalculateHeightWithoutDetail( a, b ) + GGTerrain::GGTerrain_DetailAt( a, b ), GGTerrain::GGTerrain_CalculateHeightWithoutDetail( a, b ) );
			return true;
		}
		if ( _stricmp( what, "offer" ) == 0 && sscanf_s( pArg, "%*s %d", &mode ) == 1 ) GGTerrain::g_bSculptDetailOffered = mode != 0;
		if ( _stricmp( what, "tick" ) == 0 && sscanf_s( pArg, "%*s %d", &mode ) == 1 ) GGTerrain::g_bSculptDetail = mode != 0;
		if ( _stricmp( what, "clear" ) == 0 ) GGTerrain::GGTerrain_DetailClear();
		if ( _stricmp( what, "undo" ) == 0 ) undosys_undoevent();
		if ( _stricmp( what, "redo" ) == 0 ) undosys_redoevent();
		int changed = 0;
		if ( _stricmp( what, "brush" ) == 0 && sscanf_s( pArg, "%*s %d %f %f %f %f %f %d", &mode, &a, &b, &c, &d, &e, &times ) >= 5 )
		{
			GGTerrain::GGTerrain_DetailStrokeStart();
			for ( int i = 0; i < times && i < 1000; i++ ) changed += GGTerrain::GGTerrain_DetailBrush( mode, a, b, c, d, e ) ? 1 : 0;
			GGTerrain::GGTerrain_DetailStrokeEnd();
		}
		_snprintf( pResult, resultSize, "OK: DETAIL_TEST tiles=%d changed=%d offered=%d ticked=%d", GGTerrain::GGTerrain_DetailTiles(), changed, GGTerrain::g_bSculptDetailOffered ? 1 : 0, GGTerrain::g_bSculptDetail ? 1 : 0 );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_INSERT" ) == 0 )
	{
		// SPLINE_INSERT si segment t: a point put into a spline at t (0-1) of a segment, as Shift+click on its line does, and baked
		// again on the next editor frame; t 0: nothing put in, its id, points and curve only. For the tests
		int si = -1, seg = -1, ni = -1;
		float t = 0;
		if ( pArg ) sscanf_s( pArg, "%d %d %f", &si, &seg, &t );
		if ( si < 0 || si >= (int)g_Splines.size() || seg < 0 || seg >= (int)g_Splines[ si ].nodes.size() || !(t >= 0 && t < 1) ) { sprintf_s( pResult, resultSize, "FAIL: SPLINE_INSERT si segment t" ); return true; }
		if ( t > 0 )
		{
			ni = spline_insertnode( si, seg, t );
			g_SplineForceBake.insert( g_Splines[ si ].id );
			spline_modified();
		}
		const sSpline& s = g_Splines[ si ];
		sprintf_s( pResult, resultSize, "OK: SPLINE_INSERT id=%d node=%d nodes=%d curve=%d closed=%d", s.id, ni, (int)s.nodes.size(), s.curve, s.closed );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_SETROAD" ) == 0 )
	{
		// SPLINE_SETROAD id key value: carriageway 0|1, fill 0|1, pavesides 0-3, pavewidth units, closed 0|1, copypave id (the
		// pavement's tile and textures from another road); baked on the next editor frames
		int id = 0;
		char key[ 32 ] = "";
		float value = 0;
		if ( !pArg || sscanf_s( pArg, "%d %31s %f", &id, key, (unsigned)sizeof(key), &value ) != 3 ) { sprintf_s( pResult, resultSize, "FAIL: SPLINE_SETROAD id key value" ); return true; }
		sSpline* pS = nullptr;
		for ( sSpline& s : g_Splines ) if ( s.id == id ) pS = &s;
		if ( !pS ) { sprintf_s( pResult, resultSize, "FAIL: SPLINE_SETROAD no spline %d", id ); return true; }
		sSplineRoad& r = pS->road;
		if ( _stricmp( key, "linewear" ) == 0 || _stricmp( key, "asphaltwear" ) == 0 || _stricmp( key, "wear" ) == 0 )
		{
			// linewear 0-1, asphaltwear 0-1 (below 0: the same as its lines), wear 0: only read
			if ( _stricmp( key, "linewear" ) == 0 ) r.markWear = value;
			else if ( _stricmp( key, "asphaltwear" ) == 0 ) { r.wearSame = value < 0 ? 1 : 0; if ( value >= 0 ) r.wearAsphalt = value; }
			if ( _stricmp( key, "wear" ) != 0 ) spline_modified();
			sprintf_s( pResult, resultSize, "OK: SPLINE_SETROAD %d linewear=%.2f asphaltsame=%d asphaltwear=%.2f", id, r.markWear, r.wearSame, r.wearAsphalt );
			return true;
		}
		if ( _stricmp( key, "pavingwear" ) == 0 || _stricmp( key, "pavingmoss" ) == 0 || _stricmp( key, "pavingrelief" ) == 0 || _stricmp( key, "paving" ) == 0 )
		{
			// pavingwear 0-1, pavingmoss 0-1, pavingrelief 0-3, paving 0: only read
			if ( _stricmp( key, "pavingwear" ) == 0 ) r.wearPave = value;
			else if ( _stricmp( key, "pavingmoss" ) == 0 ) r.mossPave = value;
			else if ( _stricmp( key, "pavingrelief" ) == 0 ) r.reliefPave = value;
			if ( _stricmp( key, "paving" ) != 0 ) spline_modified();
			sprintf_s( pResult, resultSize, "OK: SPLINE_SETROAD %d pavingwear=%.2f pavingmoss=%.2f pavingrelief=%.2f", id, r.wearPave, r.mossPave, r.reliefPave );
			return true;
		}
		if ( _stricmp( key, "carriageway" ) == 0 ) r.carriageway = value != 0 ? 1 : 0;
		else if ( _stricmp( key, "fill" ) == 0 ) r.paveFill = value != 0 ? 1 : 0;
		else if ( _stricmp( key, "pavesides" ) == 0 ) r.paveSides = (int)value & 3;
		else if ( _stricmp( key, "pavewidth" ) == 0 ) r.paveWidth = value;
		else if ( _stricmp( key, "closed" ) == 0 ) pS->closed = value != 0 && pS->nodes.size() > 2 ? 1 : 0;
		else if ( _stricmp( key, "copypave" ) == 0 )
		{
			for ( const sSpline& o : g_Splines )
			{
				if ( o.id != (int)value ) continue;
				strcpy_s( r.paveTile, o.road.paveTile ); strcpy_s( r.paveColour, o.road.paveColour );
				strcpy_s( r.paveNormal, o.road.paveNormal ); strcpy_s( r.paveSurface, o.road.paveSurface );
				r.paveTileSize = o.road.paveTileSize; r.paveKerb = o.road.paveKerb; r.material = o.road.material;
			}
		}
		else { sprintf_s( pResult, resultSize, "FAIL: SPLINE_SETROAD key %s", key ); return true; }
		g_SplineForceBake.insert( pS->id );
		spline_modified();
		sprintf_s( pResult, resultSize, "OK: SPLINE_SETROAD %d %s %g (carriageway=%d fill=%d sides=%d closed=%d)", id, key, value, r.carriageway, r.paveFill, spline_pavesides( *pS ), pS->closed );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_SETFILL" ) == 0 )
	{
		// SPLINE_SETFILL id key value: a fill's own paving (a Fill Block's, or a Paved Area's inside): mode 0-2 (the roads',
		// fill only, whole block), grid 0-2 (longest side, square to the world, angle), angle degrees, tilesize units,
		// texture <colour file under Files>, tile <.fpe under the entity bank>; built on the next editor frames
		int id = 0;
		char key[ 32 ] = "", value[ 260 ] = "";
		if ( !pArg || sscanf_s( pArg, "%d %31s %259[^\n]", &id, key, (unsigned)sizeof(key), value, (unsigned)sizeof(value) ) != 3 ) { sprintf_s( pResult, resultSize, "FAIL: SPLINE_SETFILL id key value" ); return true; }
		sSpline* pS = nullptr;
		for ( sSpline& s : g_Splines ) if ( s.id == id ) pS = &s;
		if ( !pS ) { sprintf_s( pResult, resultSize, "FAIL: SPLINE_SETFILL no spline %d", id ); return true; }
		sSplineRoad& r = pS->road;
		if ( _stricmp( key, "mode" ) == 0 ) r.fillMode = std::min( (int)SPLINE_FILLMODE_BLOCK, std::max( 0, atoi( value ) ) );
		else if ( _stricmp( key, "grid" ) == 0 ) r.fillGrid = std::min( (int)SPLINE_FILLGRID_ANGLE, std::max( 0, atoi( value ) ) );
		else if ( _stricmp( key, "angle" ) == 0 ) r.fillAngle = (float)atof( value );
		else if ( _stricmp( key, "tilesize" ) == 0 ) r.fillTileSize = std::max( 1.0f, (float)atof( value ) );
		else if ( _stricmp( key, "texture" ) == 0 )
		{
			memset( r.fillTile, 0, sizeof(r.fillTile) );
			memset( r.fillColour, 0, sizeof(r.fillColour) );
			strcpy_s( r.fillColour, 260, value );
			spline_filltextures( r, false );
		}
		else if ( _stricmp( key, "tile" ) == 0 )
		{
			memset( r.fillTile, 0, sizeof(r.fillTile) );
			strcpy_s( r.fillTile, 260, value );
			spline_filltextures( r, true );
		}
		else { sprintf_s( pResult, resultSize, "FAIL: SPLINE_SETFILL key %s", key ); return true; }
		spline_modified();
		sprintf_s( pResult, resultSize, "OK: SPLINE_SETFILL %d %s (mode=%d grid=%d angle=%.1f tile=%.2f colour=%s normal=%s surface=%s)", id, key, r.fillMode, r.fillGrid, r.fillAngle, r.fillTileSize,
			r.fillColour, r.fillNormal[0] ? "yes" : "no", r.fillSurface[0] ? "yes" : "no" );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_ROUNDENDS" ) == 0 )
	{
		// SPLINE_ROUNDENDS [0|1]: two road ends meeting at an angle make a whole corner (1, the default), or end square as
		// before (0); takes effect at the next pavement build (SPLINE_PAVEDUMP builds them all)
		if ( pArg && *pArg ) g_iSplineRoundEnds = atoi( pArg ) ? 1 : 0;
		sprintf_s( pResult, resultSize, "OK: SPLINE_ROUNDENDS %d", g_iSplineRoundEnds );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_FILLGRID" ) == 0 )
	{
		// SPLINE_FILLGRID [0|1]: a fill's pavements and fill tiled as one on its grid (1, the default), or as before (0: each
		// pavement along its kerb, the fill square to the world)
		if ( pArg && *pArg ) g_iSplineFillGrid = atoi( pArg ) ? 1 : 0;
		sprintf_s( pResult, resultSize, "OK: SPLINE_FILLGRID %d", g_iSplineFillGrid );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_FILLS" ) == 0 )
	{
		// SPLINE_FILLS [x z | id n]: every fill (its spline, open or not, cells, area, how far in, its top's range) and the
		// pavement chunks built; with a point, the fill there and its top; with an id, that spline's fill alone
		spline_fillregions( false );
		int n = sprintf_s( pResult, resultSize, "OK: SPLINE_FILLS fills=%d chunks=%d", (int)g_SplineFills.size(), (int)g_SplinePaveChunks.size() );
		float px = 0, pz = 0;
		int only = -1;
		if ( pArg && sscanf_s( pArg, "id %d", &only ) == 1 ) {}
		else if ( pArg && sscanf_s( pArg, "%f %f", &px, &pz ) == 2 )
		{
			const sSplineFill* pF = spline_fillat( px, pz );
			n += sprintf_s( pResult + n, resultSize - n, " | at (%.0f %.0f): %s top=%.1f", px, pz, pF ? g_Splines[ pF->si ].name : "none", pF ? spline_fillheight( *pF, px, pz ) : 0.0f );
		}
		for ( const sSplineFill& f : g_SplineFills )
		{
			if ( only >= 0 && g_Splines[ f.si ].id != only ) continue;
			if ( n > resultSize - 500 ) break;
			float lo = FLT_MAX, hi = -FLT_MAX;
			for ( size_t c = 0; c < f.in.size() && c < f.Y.size(); c++ ) if ( f.in[c] ) { lo = std::min( lo, f.Y[c] ); hi = std::max( hi, f.Y[c] ); }
			n += sprintf_s( pResult + n, resultSize - n, " | %d %s kind=%d open=%d cells=%d area=%.0f,%.0f,%.0f,%.0f in=%.0f top=%.1f..%.1f", f.si, g_Splines[ f.si ].name, g_Splines[ f.si ].kind,
				f.bOpen ? 1 : 0, f.cells, f.bounds[0], f.bounds[1], f.bounds[2], f.bounds[3], f.maxDist, lo, hi );
			// its grid as built (the rows' way in degrees, where they start), the longest side's, and its own paving
			n += sprintf_s( pResult + n, resultSize - n, " id=%d grid=%.4f,%.4f,%.2f,%.2f long=%.4f,%.4f,%.2f,%.2f paving=%d mode=%d tile=%.3f", g_Splines[ f.si ].id, f.ax, f.az, f.ox, f.oz,
				f.longAx, f.longAz, f.longOx, f.longOz, f.material, f.mode, f.tile );
		}
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_FILLDUMP" ) == 0 )
	{
		// SPLINE_FILLDUMP id file: a fill's grid, a line a cell (x z in D W H K Y: inside, the kerb outline's distance, the
		// nearest pavement's width, the pavements' surface and kerb there, the paving's top)
		int id = 0;
		char file[ 512 ] = "";
		if ( !pArg || sscanf_s( pArg, "%d %511[^\n]", &id, file, (unsigned)sizeof(file) ) != 2 )
		{
			sprintf_s( pResult, resultSize, "FAIL: SPLINE_FILLDUMP id file" );
			return true;
		}
		spline_fillregions( false );
		for ( const sSplineFill& f : g_SplineFills )
		{
			if ( g_Splines[ f.si ].id != id ) continue;
			FILE* fp = nullptr;
			if ( fopen_s( &fp, file, "w" ) != 0 || !fp )
			{
				sprintf_s( pResult, resultSize, "FAIL: SPLINE_FILLDUMP cannot write %s", file );
				return true;
			}
			for ( int iz = 0; iz < f.nz; iz++ )
			{
				for ( int ix = 0; ix < f.nx; ix++ )
				{
					const size_t c = (size_t)iz * f.nx + ix;
					if ( c >= f.Y.size() ) continue;
					fprintf( fp, "%.0f %.0f %d %.1f %.1f %.2f %.2f %.2f\n", f.x0 + ix * SPLINE_FILL_STEP, f.z0 + iz * SPLINE_FILL_STEP, (int)f.in[c],
						f.D[c] == FLT_MAX ? -1.0f : f.D[c], f.W[c], f.H[c], f.K[c], f.Y[c] );
				}
			}
			fclose( fp );
			sprintf_s( pResult, resultSize, "OK: SPLINE_FILLDUMP %d cells %d by %d", f.cells, f.nx, f.nz );
			return true;
		}
		sprintf_s( pResult, resultSize, "FAIL: SPLINE_FILLDUMP no fill for spline %d", id );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_GRADEFIX" ) == 0 )
	{
		// SPLINE_GRADEFIX [0|1]: two pins a road's Max Grade can't climb between met by the grade they need (1, the default),
		// or the grade pass as before (0), for the bakes from now; no argument answers
		if ( pArg && *pArg ) g_bSplineGradeFix = atoi( pArg ) != 0;
		sprintf_s( pResult, resultSize, "OK: SPLINE_GRADEFIX %d", g_bSplineGradeFix ? 1 : 0 );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_LINEDUMP" ) == 0 )
	{
		// SPLINE_LINEDUMP id file: a road's centre line as baked, a line a sample (x z height)
		int id = 0;
		char file[ 512 ] = "";
		if ( !pArg || sscanf_s( pArg, "%d %511[^\n]", &id, file, (unsigned)sizeof(file) ) != 2 )
		{
			sprintf_s( pResult, resultSize, "FAIL: SPLINE_LINEDUMP id file" );
			return true;
		}
		for ( const sSpline& s : g_Splines )
		{
			if ( s.id != id ) continue;
			FILE* fp = nullptr;
			if ( fopen_s( &fp, file, "w" ) != 0 || !fp )
			{
				sprintf_s( pResult, resultSize, "FAIL: SPLINE_LINEDUMP cannot write %s", file );
				return true;
			}
			for ( const sSplineBakeSample& b : s.bakedLine ) fprintf( fp, "%.2f %.2f %.3f\n", b.x, b.z, b.h );
			fclose( fp );
			sprintf_s( pResult, resultSize, "OK: SPLINE_LINEDUMP %d samples bakes %d", (int)s.bakedLine.size(), s.bakeCount );
			return true;
		}
		sprintf_s( pResult, resultSize, "FAIL: SPLINE_LINEDUMP no spline %d", id );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_PROFILEMODE" ) == 0 )
	{
		// SPLINE_PROFILEMODE [0|1]: how a road's pins correct its profile for the bakes from now (1 near each pin, the default;
		// 0 linearly between pins, as before 2026-11-05), for an A/B; no argument answers
		if ( pArg && *pArg ) g_iSplineProfileMode = atoi( pArg ) ? 1 : 0;
		sprintf_s( pResult, resultSize, "OK: SPLINE_PROFILEMODE %d", g_iSplineProfileMode );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_DUMPBAKED" ) == 0 )
	{
		// SPLINE_DUMPBAKED <path>: every spline's baked texels written to <path> as records of int32 spline index, uint16 x,
		// uint16 z (the height map's column and row), so a height map's change can be told road by road
		FILE* f = nullptr;
		if ( !pArg || !*pArg || fopen_s( &f, pArg, "wb" ) != 0 || !f )
		{
			sprintf_s( pResult, resultSize, "FAIL: SPLINE_DUMPBAKED <path>" );
			return true;
		}
		size_t records = 0;
		for ( int si = 0; si < (int)g_Splines.size(); si++ )
		{
			for ( const sSplineBakeTexel& b : g_Splines[ si ].baked )
			{
				const int32_t s = si;
				fwrite( &s, sizeof(s), 1, f );
				fwrite( &b.x, sizeof(b.x), 1, f );
				fwrite( &b.z, sizeof(b.z), 1, f );
				records++;
			}
		}
		fclose( f );
		sprintf_s( pResult, resultSize, "OK: SPLINE_DUMPBAKED %d records", (int)records );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_ENTITY" ) == 0 )
	{
		// SPLINE_ENTITY e: whether entity e stands (its maintype), where, its bank entity and its tag
		const int e = pArg ? atoi( pArg ) : 0;
		if ( e <= 0 || e > g.entityelementlist )
		{
			sprintf_s( pResult, resultSize, "FAIL: SPLINE_ENTITY e (1 to %d)", g.entityelementlist );
			return true;
		}
		const entityeleproftype& p = t.entityelement[ e ].eleprof;
		sprintf_s( pResult, resultSize, "OK: SPLINE_ENTITY %d maintype %d bank %d at %.0f %.0f %.0f tag %08X %d %d", e, t.entityelement[ e ].maintype,
			t.entityelement[ e ].bankindex, t.entityelement[ e ].x, t.entityelement[ e ].y, t.entityelement[ e ].z,
			(unsigned)p.iObjectReserved1, p.iObjectReserved2, p.iObjectReserved3 );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_TREETEST" ) == 0 )
	{
		// for the tests of trees kept from roads (GGTREES_FLAG_KEEPFROMROADS):
		//   pavement si fraction side offset: the point offset units past the baked core's edge (a road's kerb) on side 1 (right
		//     of its direction) or -1, at a fraction of its baked line; the ground there and the pad (the pavement and margin)
		//   add x z type keep: a tree planted there (scale 128), with keep 1 kept from roads and user moved: its id
		//   get id: whether the slot is shown, its place and flags
		//   keepoff x z r: the brushes' Keep Off Roads over a square; count: the trees shown map-wide, kept and user moved
		//   invalid id 0|1: the slot marked invalid (under the water line, on steep ground) or valid again
		char sub[16] = "";
		if ( pArg ) sscanf_s( pArg, "%15s", sub, (unsigned)sizeof(sub) );
		if ( _stricmp( sub, "pavement" ) == 0 )
		{
			int si = -1, side = 1;
			float f = 0.5f, offset = 0;
			sscanf_s( pArg, "%*s %d %f %d %f", &si, &f, &side, &offset );
			if ( si < 0 || si >= (int)g_Splines.size() )
			{
				sprintf_s( pResult, resultSize, "FAIL: SPLINE_TREETEST pavement si fraction side offset" );
				return true;
			}
			sSpline& s = g_Splines[ si ];
			spline_ensureline( s );
			if ( s.bakedLine.size() < 2 )
			{
				sprintf_s( pResult, resultSize, "FAIL: SPLINE_TREETEST: spline %d has no baked line", si );
				return true;
			}
			const int n = (int)s.bakedLine.size();
			const int i = std::min( n - 2, std::max( 0, (int)(f * (n - 1)) ) );
			const sSplineBakeSample& p = s.bakedLine[ i ];
			const sSplineBakeSample& q = s.bakedLine[ i + 1 ];
			float dx = q.x - p.x, dz = q.z - p.z;
			const float len = sqrtf( dx * dx + dz * dz );
			if ( len > 0 ) { dx /= len; dz /= len; }
			// right of the direction as the bake tells a side (spline_bakeshape): (-dz, dx)
			const float d = s.bakedHalfCore + offset;
			const float x = p.x - dz * d * (float)side, z = p.z + dx * d * (float)side;
			sprintf_s( pResult, resultSize, "OK: x=%.1f z=%.1f y=%.1f halfcore=%.1f pad=%.1f treemargin=%.1f", x, z, spline_groundy( x, z ),
				s.bakedHalfCore, p.pad, s.bakedTreeMargin );
			return true;
		}
		if ( _stricmp( sub, "add" ) == 0 )
		{
			float x = 0, z = 0;
			int type = 0, keep = 0;
			if ( sscanf_s( pArg, "%*s %f %f %d %d", &x, &z, &type, &keep ) < 3 )
			{
				sprintf_s( pResult, resultSize, "FAIL: SPLINE_TREETEST add x z type keep" );
				return true;
			}
			const int id = GGTrees::GGTrees_AddTree( x, z, (uint32_t)type, 128 );
			if ( id >= 0 && keep ) GGTrees::GGTrees_SetTreeFlags( (uint32_t)id, GGTrees::GGTREES_FLAG_KEEPFROMROADS | GGTrees::GGTREES_FLAG_USERMOVED, 0 );
			GGTrees::GGTrees_RefreshRect( x - 200.0f, z - 200.0f, x + 200.0f, z + 200.0f );
			sprintf_s( pResult, resultSize, "%s: id=%d", id >= 0 ? "OK" : "FAIL", id );
			return true;
		}
		if ( _stricmp( sub, "get" ) == 0 )
		{
			int id = -1;
			sscanf_s( pArg, "%*s %d", &id );
			GGTrees::GGTreeSlot slot;
			if ( id < 0 || !GGTrees::GGTrees_GetTreeSlot( (uint32_t)id, &slot ) )
			{
				sprintf_s( pResult, resultSize, "OK: id=%d shown=0", id );
				return true;
			}
			sprintf_s( pResult, resultSize, "OK: id=%d shown=1 x=%.1f z=%.1f keep=%d usermoved=%d data=0x%08X", id, slot.x, slot.z,
				(slot.data & GGTrees::GGTREES_FLAG_KEEPFROMROADS) ? 1 : 0, (slot.data & GGTrees::GGTREES_FLAG_USERMOVED) ? 1 : 0, slot.data );
			return true;
		}
		if ( _stricmp( sub, "invalid" ) == 0 )
		{
			// invalid id 0|1: the slot marked as under the water line or on steep ground (the height pass's rule), or valid again,
			// for the test that a road's bake hides such a tree too and it stays hidden when the rule changes
			int id = -1, invalid = 1;
			sscanf_s( pArg, "%*s %d %d", &id, &invalid );
			GGTrees::GGTrees_SetTreeInvalid( (uint32_t)id, invalid );
			sprintf_s( pResult, resultSize, "OK: id=%d invalid=%d", id, invalid ? 1 : 0 );
			return true;
		}
		if ( _stricmp( sub, "keepoff" ) == 0 )
		{
			// keepoff x z r: the brushes' Keep Off Roads over that square, as the tree brush's hook calls it after a stroke
			float x = 0, z = 0, r = 0;
			if ( sscanf_s( pArg, "%*s %f %f %f", &x, &z, &r ) < 3 )
			{
				sprintf_s( pResult, resultSize, "FAIL: SPLINE_TREETEST keepoff x z r" );
				return true;
			}
			spline_keepofftrees( x - r, z - r, x + r, z + r );
			sprintf_s( pResult, resultSize, "OK: keepoff (%.0f, %.0f) r %.0f, keep off roads %d", x, z, r, g_bSplineTreeKeep ? 1 : 0 );
			return true;
		}
		if ( _stricmp( sub, "count" ) == 0 )
		{
			// count: the trees shown over the whole map, and those kept from roads and user moved among them
			const float E = GGTerrain::GGTerrain_GetEditableSize();
			std::vector<GGTrees::GGTreeSlot> all;
			GGTrees::GGTrees_GetTreesInRect( -E, -E, E, E, all );
			int keep = 0, moved = 0;
			for ( const GGTrees::GGTreeSlot& t : all )
			{
				if ( t.data & GGTrees::GGTREES_FLAG_KEEPFROMROADS ) keep++;
				if ( t.data & GGTrees::GGTREES_FLAG_USERMOVED ) moved++;
			}
			// the kept trees the engine itself leaves undrawn: under a flattened area (data bit 3) or invalid on a slope or under
			// the water (bit 4), with the first places of each
			int keptAll = 0, keptFlat = 0, keptInvalid = 0;
			std::string where;
			GGTrees::GGTreeSlot slot;
			for ( uint32_t id = 0; id < 700000; id++ )
			{
				if ( !GGTrees::GGTrees_GetTreeSlot( id, &slot ) || !(slot.data & GGTrees::GGTREES_FLAG_KEEPFROMROADS) ) continue;
				keptAll++;
				const bool bFlat = (slot.data & 0x8) != 0, bInvalid = (slot.data & 0x10) != 0;
				keptFlat += bFlat ? 1 : 0;
				keptInvalid += bInvalid ? 1 : 0;
				if ( (bFlat || bInvalid) && where.size() < 3000 )
				{
					char one[64];
					sprintf_s( one, sizeof(one), " %s%.0f,%.0f", bFlat ? "F" : "I", slot.x, slot.z );
					where += one;
				}
			}
			sprintf_s( pResult, resultSize, "OK: shown=%d keep=%d usermoved=%d keptall=%d keptflattened=%d keptinvalid=%d hidden:%s",
				(int)all.size(), keep, moved, keptAll, keptFlat, keptInvalid, where.c_str() );
			return true;
		}
		sprintf_s( pResult, resultSize, "FAIL: SPLINE_TREETEST pavement|add|get|invalid|keepoff|count" );
		return true;
	}
	if ( _stricmp( pCmd, "FLATAREAS_DUMP" ) == 0 )
	{
		// FLATAREAS_DUMP path: every live flat area as the editor made them at load (auto flatten pads, which flatten the
		// ground, and Clear Grass and Trees areas, which leave it; the trees and grass inside either are not drawn), a
		// tab-separated line each: its id, kind, centre, size (a circle's diameter), angle, and the element that owns it
		// (eleprof.iFlattenID; -1 when none names it, several when more than one does) with its name, bank file, Clear
		// Grass and Trees tick (0 unset, 1 yes, 2 no), the bank's autoflatten mode and the element's switch, static flag and
		// position; then the elements whose iFlattenID names no live area
		if ( !pArg || !pArg[0] )
		{
			sprintf_s( pResult, resultSize, "FAIL: FLATAREAS_DUMP <path>" );
			return true;
		}
		std::vector<GGTerrain::GGTerrainFlatAreaShape> shapes( 50000 );
		int n = GGTerrain::GGTerrain_GetFlatAreasInRect( -1e9f, -1e9f, 1e9f, 1e9f, shapes.data(), (int)shapes.size() );
		if ( n < 0 )
		{
			sprintf_s( pResult, resultSize, "FAIL: FLATAREAS_DUMP: more than %d flat areas", (int)shapes.size() );
			return true;
		}
		std::unordered_map<uint32_t, std::vector<int>> owners;
		for ( int e = 1; e <= g.entityelementlist && e < (int)t.entityelement.size(); e++ )
		{
			if ( t.entityelement[ e ].bankindex > 0 && t.entityelement[ e ].eleprof.iFlattenID >= 0 )
				owners[ (uint32_t)t.entityelement[ e ].eleprof.iFlattenID ].push_back( e );
		}
		FILE* fp = nullptr;
		if ( fopen_s( &fp, pArg, "w" ) != 0 || !fp )
		{
			sprintf_s( pResult, resultSize, "FAIL: FLATAREAS_DUMP: cannot write %s", pArg );
			return true;
		}
		fprintf( fp, "id\tkind\tx\tz\tsizex\tsizez\tangle\towner\tname\tbank\tcleartick\tautoflatten\tautoflattenon\tstatic\tex\tey\tez\n" );
		int owned = 0, shared = 0;
		std::unordered_set<uint32_t> live;
		for ( int i = 0; i < n; i++ )
		{
			const GGTerrain::GGTerrainFlatAreaShape& a = shapes[ i ];
			live.insert( a.id );
			const char* pKind = a.vegetationOnly ? "vegetation" : (a.type == GGTERRAIN_FLAT_AREA_TYPE_CIRCLE ? "flattencircle" : "flattenrect");
			auto it = owners.find( a.id );
			if ( it == owners.end() )
			{
				fprintf( fp, "%u\t%s\t%.1f\t%.1f\t%.1f\t%.1f\t%.1f\t-1\t\t\t\t\t\t\t\t\t\n", a.id, pKind, a.x, a.z, a.sizeX, a.sizeZ, a.angle );
				continue;
			}
			owned++;
			if ( it->second.size() > 1 ) shared++;
			for ( int e : it->second )
			{
				const int bank = t.entityelement[ e ].bankindex;
				fprintf( fp, "%u\t%s\t%.1f\t%.1f\t%.1f\t%.1f\t%.1f\t%d\t%s\t%s\t%d\t%d\t%d\t%d\t%.1f\t%.1f\t%.1f\n", a.id, pKind, a.x, a.z, a.sizeX,
					a.sizeZ, a.angle, e, t.entityelement[ e ].eleprof.name_s.Get(), bank < (int)t.entitybank_s.size() ? t.entitybank_s[ bank ].Get() : "",
					t.entityelement[ e ].iClearVegetation, t.entityprofile[ bank ].autoflatten, t.entityelement[ e ].eleprof.bAutoFlatten ? 1 : 0,
					t.entityelement[ e ].staticflag, t.entityelement[ e ].x, t.entityelement[ e ].y, t.entityelement[ e ].z );
			}
		}
		int stale = 0;
		for ( auto& o : owners )
		{
			if ( live.count( o.first ) ) continue;
			for ( int e : o.second )
			{
				stale++;
				fprintf( fp, "%u\tstale\t\t\t\t\t\t%d\t%s\t\t\t\t\t\t\t\t\n", o.first, e, t.entityelement[ e ].eleprof.name_s.Get() );
			}
		}
		fclose( fp );
		sprintf_s( pResult, resultSize, "OK: FLATAREAS_DUMP %d areas, %d owned (%d by more than one element), %d unowned, %d elements naming no live area -> %s",
			n, owned, shared, n - owned, stale, pArg );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_PAVEPAINT" ) == 0 )
	{
		// SPLINE_PAVEPAINT [0|1]: the road's paint run on under its pavements past the kerb (1, the default) or stopped at the
		// kerb as before (0); takes effect at the next bake (SPLINE_REBAKE)
		if ( pArg && (pArg[0] == '0' || pArg[0] == '1') ) g_bSplinePaintUnderPavement = pArg[0] == '1';
		sprintf_s( pResult, resultSize, "OK: SPLINE_PAVEPAINT %d", g_bSplinePaintUnderPavement ? 1 : 0 );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_MARKDUMP" ) == 0 )
	{
		// SPLINE_MARKDUMP file: every road's markings made again and written to the file: its roads ("R si width edges
		// junctions paveradius name"), the nodes at a junction ("N si node junction x z") and each painted piece ("P si side
		// ax az bx bz dash gap", side -1 the left edge line, 1 the right, 0 another line), and each edge line part dropped or
		// dashed ("X si side ax az bx bz at why road": at 2 dropped, 1 at a junction; why 1 on an earlier road's carriageway,
		// 2 on another's, 3 at an earlier road's kerbed corner, 4 at another's; the road that answered); ends "DONE pieces"
		char file[512] = "";
		if ( !pArg || sscanf_s( pArg, "%511s", file, (unsigned)sizeof(file) ) != 1 )
		{
			sprintf_s( pResult, resultSize, "ERROR: SPLINE_MARKDUMP file" );
			return true;
		}
		FILE* pFile = nullptr;
		fopen_s( &pFile, file, "w" );
		if ( !pFile )
		{
			sprintf_s( pResult, resultSize, "ERROR: SPLINE_MARKDUMP cannot write %s", file );
			return true;
		}
		int iPieces = 0;
		for ( int si = 0; si < (int)g_Splines.size(); si++ )
		{
			const sSpline& s = g_Splines[ si ];
			if ( s.kind != SPLINE_KIND_ROAD ) continue;
			fprintf( pFile, "R %d %.1f %d %d %.1f %s\n", si, s.road.width, s.road.markEdges, s.road.markJunctions, s.road.paveRadius, s.name );
			for ( int k = 0; k < (int)s.nodes.size(); k++ )
			{
				fprintf( pFile, "M %d %d %d %.1f %.1f\n", si, k, (int)s.nodes.size(), s.nodes[ k ].x, s.nodes[ k ].z );
				if ( s.nodes[ k ].junction ) fprintf( pFile, "N %d %d %d %.1f %.1f\n", si, k, s.nodes[ k ].junction, s.nodes[ k ].x, s.nodes[ k ].z );
			}
			sSplineMarkings marks;
			g_pSplineMarkWhy = pFile;
			spline_markings( si, marks );
			g_pSplineMarkWhy = nullptr;
			for ( size_t p = 0; p < marks.pieces.size(); p++ )
			{
				const GGTerrain::GGTerrainMarking& piece = marks.pieces[ p ];
				fprintf( pFile, "P %d %d %.1f %.1f %.1f %.1f %.1f %.1f\n", si, p < marks.side.size() ? (int)marks.side[ p ] : 0,
					piece.ax, piece.az, piece.bx, piece.bz, piece.dash, piece.gap );
				iPieces++;
			}
		}
		fprintf( pFile, "DONE %d\n", iPieces );
		fclose( pFile );
		sprintf_s( pResult, resultSize, "OK: SPLINE_MARKDUMP %d pieces to %s", iPieces, file );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_PAVEDUMP" ) == 0 )
	{
		// SPLINE_PAVEDUMP x0 z0 x1 z1 file: every pavement built again on the next update, its roads ("R si material sides
		// width tile halfwidth name") and each top triangle with its middle in the rectangle ("T si material side", x z u v at
		// each corner, then its grid triangle's side by side weights: its own strip's and the strip it takes tiles from, that
		// strip's owner and its own strip's other road, -1 none) written to the file, which ends "DONE chunks"
		float r[4] = { 0, 0, 0, 0 };
		char file[512] = "";
		if ( !pArg || sscanf_s( pArg, "%f %f %f %f %511s", &r[0], &r[1], &r[2], &r[3], file, (unsigned)sizeof(file) ) != 5 )
		{
			sprintf_s( pResult, resultSize, "ERROR: SPLINE_PAVEDUMP x0 z0 x1 z1 file" );
			return true;
		}
		if ( g_pSplinePaveDump ) fclose( g_pSplinePaveDump );
		g_pSplinePaveDump = nullptr;
		fopen_s( &g_pSplinePaveDump, file, "w" );
		if ( !g_pSplinePaveDump )
		{
			sprintf_s( pResult, resultSize, "ERROR: SPLINE_PAVEDUMP cannot write %s", file );
			return true;
		}
		memcpy( g_fSplinePaveDumpRect, r, sizeof(r) );
		spline_deletepavements();
		g_SplinePaveApplied = 0;
		sprintf_s( pResult, resultSize, "OK: SPLINE_PAVEDUMP %.0f %.0f %.0f %.0f %s (written on the next update)", r[0], r[1], r[2], r[3], file );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_HOLDNODE" ) == 0 )
	{
		// SPLINE_HOLDNODE si ni y [hold]: Hold Height on a road's node at y, as the node panel's checkbox and Height set it (at
		// a junction on every node there), hold 0 lets it follow the ground again; baked on the next editor frame
		int si = -1, ni = -1, hold = 1;
		float y = 0;
		if ( !pArg || sscanf_s( pArg, "%d %d %f %d", &si, &ni, &y, &hold ) < 3 || si < 0 || si >= (int)g_Splines.size() || g_Splines[ si ].kind != SPLINE_KIND_ROAD
			|| ni < 0 || ni >= (int)g_Splines[ si ].nodes.size() )
		{
			sprintf_s( pResult, resultSize, "ERROR: SPLINE_HOLDNODE si ni y [hold]" );
			return true;
		}
		sSplineNode& node = g_Splines[ si ].nodes[ ni ];
		const float before = node.y;
		const int junction = node.junction;
		for ( sSpline& other : g_Splines )
		{
			for ( sSplineNode& n : other.nodes )
			{
				if ( &n != &node && (junction == 0 || n.junction != junction) ) continue;
				if ( hold ) n.flags |= SPLINE_NODE_HOLDHEIGHT;
				else n.flags &= ~SPLINE_NODE_HOLDHEIGHT;
				n.y = hold ? y : spline_groundy( n.x, n.z );
			}
		}
		g_SplineForceBake.insert( g_Splines[ si ].id );
		spline_modified();
		sprintf_s( pResult, resultSize, "OK: SPLINE_HOLDNODE spline %d (%s) node %d at %.0f,%.0f y %.1f -> %.1f hold %d junction %d", si, g_Splines[ si ].name, ni, node.x, node.z, before, node.y, hold, junction );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_FLATTEN" ) == 0 )
	{
		// SPLINE_FLATTEN si n0 n1 y0 y1 pieces: a road held on a straight ramp from y0 at node n0 to y1 at node n1, whatever
		// the ground: each segment between them split into pieces on its own curve (spline_insertnode, as a click on it does)
		// and every node from n0 to n1 given Hold Height at its share of the way; a held node corrects the road only near it,
		// over the ground averaged between, so a hill between two held nodes stays under the road without the nodes between
		int si = -1, n0 = -1, n1 = -1, pieces = 1;
		float y0 = 0, y1 = 0;
		if ( !pArg || sscanf_s( pArg, "%d %d %d %f %f %d", &si, &n0, &n1, &y0, &y1, &pieces ) != 6 || si < 0 || si >= (int)g_Splines.size()
			|| g_Splines[ si ].kind != SPLINE_KIND_ROAD || n0 < 0 || n1 <= n0 || n1 >= (int)g_Splines[ si ].nodes.size() || pieces < 1 || pieces > 32 )
		{
			sprintf_s( pResult, resultSize, "ERROR: SPLINE_FLATTEN si n0 n1 y0 y1 pieces" );
			return true;
		}
		int last = n1;
		for ( int seg = n1 - 1; seg >= n0; seg-- )
		{
			// from the segment's end backwards, so the earlier split points keep their share of the curve
			for ( int k = pieces - 1; k >= 1; k-- )
			{
				if ( spline_insertnode( si, seg, (float)k / (float)( k + 1 ) ) < 0 ) break;
				last++;
			}
		}
		sSpline& s = g_Splines[ si ];
		std::vector<float> along( last - n0 + 1, 0.0f );
		for ( int i = n0 + 1; i <= last; i++ )
		{
			const float dx = s.nodes[ i ].x - s.nodes[ i - 1 ].x, dz = s.nodes[ i ].z - s.nodes[ i - 1 ].z;
			along[ i - n0 ] = along[ i - 1 - n0 ] + sqrtf( dx * dx + dz * dz );
		}
		const float total = along.back() > 0 ? along.back() : 1.0f;
		for ( int i = n0; i <= last; i++ )
		{
			sSplineNode& node = s.nodes[ i ];
			const float y = y0 + (y1 - y0) * along[ i - n0 ] / total;
			const int junction = node.junction;
			for ( sSpline& other : g_Splines )
			{
				for ( sSplineNode& n : other.nodes )
				{
					if ( &n != &node && (junction == 0 || n.junction != junction) ) continue;
					n.flags |= SPLINE_NODE_HOLDHEIGHT;
					n.y = y;
				}
			}
		}
		g_SplineForceBake.insert( s.id );
		spline_modified();
		sprintf_s( pResult, resultSize, "OK: SPLINE_FLATTEN spline %d (%s) nodes %d to %d held from %.1f to %.1f over %.0f, nodes now %d", si, s.name, n0, last, y0, y1, total, (int)s.nodes.size() );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_FLOORAT" ) == 0 )
	{
		// SPLINE_FLOORAT x z: the terrain and the editor's floor there (a pavement or fill on the terrain, as Enter finds it)
		float x = 0, z = 0;
		if ( !pArg || sscanf_s( pArg, "%f %f", &x, &z ) != 2 ) { sprintf_s( pResult, resultSize, "ERROR: SPLINE_FLOORAT x z" ); return true; }
		const float ground = spline_terrainheight( x, z ), floor = spline_floorheight( x, z );
		sprintf_s( pResult, resultSize, "OK: SPLINE_FLOORAT %.0f %.0f terrain=%.2f floor=%.2f pave=%d", x, z, ground, floor, floor != ground ? 1 : 0 );
		return true;
	}
	if ( _stricmp( pCmd, "SET_FLOORACCURATE" ) == 0 )
	{
		// SET_FLOORACCURATE [0|1]: the floor's terrain (spline_floorheight: a road layer's entities lifted onto it, Enter, the
		// harness's floor verbs) from the height data (1, the default) or the LOD chunks round the camera (0, as before);
		// answers the lifts of road layers' entities so far: calls, entities looked at and moved, their total and longest ms
		if ( pArg && *pArg ) g_iSplineFloorAccurate = atoi( pArg ) ? 1 : 0;
		sprintf_s( pResult, resultSize, "OK: SET_FLOORACCURATE %d lifts=%u looked=%u moved=%u ms=%.2f longest_ms=%.2f", g_iSplineFloorAccurate,
			g_uSplineLiftCalls, g_uSplineLiftLooked, g_uSplineLiftMoved, g_dSplineLiftMs, g_dSplineLiftMaxMs );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_LIFTCENSUS" ) == 0 )
	{
		// SPLINE_LIFTCENSUS file: every road layer's entity with its height now, its layer's height and the floor under it by
		// the camera's LOD read and by the height data, written to the file (nothing moved); answers how many and how many
		// the two reads put more than 0.05 apart
		if ( !pArg || !*pArg ) { sprintf_s( pResult, resultSize, "ERROR: SPLINE_LIFTCENSUS file" ); return true; }
		FILE* fOut = NULL;
		fopen_s( &fOut, pArg, "w" );
		if ( !fOut ) { sprintf_s( pResult, resultSize, "ERROR: SPLINE_LIFTCENSUS cannot write %s", pArg ); return true; }
		fprintf( fOut, "e\tspline\tlayer\tx\tz\ty_now\tlayer_height\tfloor_fast\tfloor_accurate\tname\n" );
		int iEntities = 0, iApart = 0;
		for ( int e = 1; e <= g.entityelementlist && e < (int)t.entityelement.size(); e++ )
		{
			entitytype& ee = t.entityelement[ e ];
			if ( ee.bankindex <= 0 || ee.eleprof.iObjectReserved1 != SPLINE_ENTITY_TAG ) continue;
			sSpline* pS = nullptr;
			for ( sSpline& s : g_Splines ) if ( s.id == ee.eleprof.iObjectReserved2 ) { pS = &s; break; }
			const int li = ee.eleprof.iObjectReserved3;
			if ( !pS || pS->kind != SPLINE_KIND_ROAD || li < 0 || li >= (int)pS->layers.size() ) continue;
			const float fast = spline_floorheight_fast( ee.x, ee.z );
			const float accurate = spline_floorover( ee.x, ee.z, [&]() { float h = 0; return GGTerrain::GGTerrain_GetHeight( ee.x, ee.z, &h, 1 ) ? h : BT_GetGroundHeight( 0, ee.x, ee.z ); }() );
			fprintf( fOut, "%d\t%d\t%d\t%.1f\t%.1f\t%.2f\t%.2f\t%.2f\t%.2f\t%s\n", e, pS->id, li, ee.x, ee.z, ee.y, pS->layers[ li ].height, fast, accurate,
				ee.eleprof.name_s.Get() );
			iEntities++;
			if ( fabsf( fast - accurate ) > 0.05f ) iApart++;
		}
		fclose( fOut );
		sprintf_s( pResult, resultSize, "OK: SPLINE_LIFTCENSUS entities=%d apart=%d", iEntities, iApart );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_FLOORAT_FILE" ) == 0 )
	{
		// SPLINE_FLOORAT_FILE in|out: SPLINE_FLOORAT at every "e k x z" line of a file (lines starting # skipped), written
		// to another as "e k x z terrain floor pave" lines under a header
		const char* pBar = pArg ? strchr( pArg, '|' ) : NULL;
		if ( !pBar || pBar == pArg || pBar[1] == 0 ) { sprintf_s( pResult, resultSize, "ERROR: SPLINE_FLOORAT_FILE in|out" ); return true; }
		std::string sIn( pArg, pBar - pArg ), sOut( pBar + 1 );
		FILE* fIn = NULL;
		FILE* fOut = NULL;
		fopen_s( &fIn, sIn.c_str(), "r" );
		if ( !fIn ) { sprintf_s( pResult, resultSize, "ERROR: SPLINE_FLOORAT_FILE cannot read %s", sIn.c_str() ); return true; }
		fopen_s( &fOut, sOut.c_str(), "w" );
		if ( !fOut ) { fclose( fIn ); sprintf_s( pResult, resultSize, "ERROR: SPLINE_FLOORAT_FILE cannot write %s", sOut.c_str() ); return true; }
		fprintf( fOut, "e\tk\tx\tz\tterrain\tfloor\tpave\n" );
		char pLine[256];
		int iPoints = 0, iSkipped = 0, iPaved = 0;
		while ( fgets( pLine, sizeof( pLine ), fIn ) )
		{
			if ( pLine[0] == '#' || pLine[0] == '\n' || pLine[0] == '\r' || pLine[0] == 0 ) continue;
			char pE[32], pK[32];
			float x = 0, z = 0;
			if ( sscanf_s( pLine, "%31s %31s %f %f", pE, (unsigned)sizeof( pE ), pK, (unsigned)sizeof( pK ), &x, &z ) != 4 ) { iSkipped++; continue; }
			const float ground = spline_terrainheight( x, z ), floor = spline_floorheight( x, z );
			fprintf( fOut, "%s\t%s\t%.2f\t%.2f\t%.2f\t%.2f\t%d\n", pE, pK, x, z, ground, floor, floor != ground ? 1 : 0 );
			iPoints++;
			if ( floor != ground ) iPaved++;
		}
		fclose( fIn );
		fclose( fOut );
		sprintf_s( pResult, resultSize, "OK: SPLINE_FLOORAT_FILE points=%d paved=%d skipped=%d", iPoints, iPaved, iSkipped );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_ENTITIESIN" ) == 0 )
	{
		// SPLINE_ENTITIESIN x0 z0 x1 z1: the live entities with an object whose position is in the rectangle, a line each: index,
		// position, the terrain and the floor under it (a pavement or fill), placed by a spline's layer, locked, its name
		float r[4] = { 0, 0, 0, 0 };
		if ( !pArg || sscanf_s( pArg, "%f %f %f %f", &r[0], &r[1], &r[2], &r[3] ) != 4 ) { sprintf_s( pResult, resultSize, "ERROR: SPLINE_ENTITIESIN x0 z0 x1 z1" ); return true; }
		int len = sprintf_s( pResult, resultSize, "OK: SPLINE_ENTITIESIN" ), count = 0;
		for ( int e = 1; e <= g.entityelementlist && e < (int)t.entityelement.size(); e++ )
		{
			entitytype& ee = t.entityelement[ e ];
			if ( ee.bankindex <= 0 || ee.obj <= 0 ) continue;
			if ( ee.x < r[0] || ee.x > r[2] || ee.z < r[1] || ee.z > r[3] ) continue;
			count++;
			if ( len > resultSize - 200 ) continue;
			char owner[ 64 ] = "";
			const int owned = spline_entityowner( e, owner, 64 ) ? 1 : 0;
			const int n = sprintf_s( pResult + len, resultSize - len, "\n%d %.1f %.1f %.1f terrain=%.1f floor=%.1f own=%d lock=%d %.40s", e, ee.x, ee.y, ee.z,
				spline_terrainheight( ee.x, ee.z ), spline_floorheight( ee.x, ee.z ), owned, ee.editorlock, ee.eleprof.name_s.Get() );
			if ( n > 0 ) len += n;
		}
		if ( len < resultSize - 40 ) sprintf_s( pResult + len, resultSize - len, "\ncount=%d", count );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_ENTERSNAP" ) == 0 )
	{
		// SPLINE_ENTERSNAP e: what Enter does to a picked entity (the editor's find floor), its height before and after and the
		// floor under it
		const int e = pArg ? atoi( pArg ) : 0;
		if ( e <= 0 || e > g.entityelementlist || e >= (int)t.entityelement.size() ) { sprintf_s( pResult, resultSize, "ERROR: SPLINE_ENTERSNAP e" ); return true; }
		const float before = t.entityelement[ e ].y;
		const int keyreturn = t.inputsys.keyreturn;
		t.inputsys.keyreturn = 1;
		t.tforceentityfindfloor = e;
		t.tforcepguppgdnkeys = 1;
		extern float editor_forceentityfindfloor( bool bPredictMode );
		editor_forceentityfindfloor( false );
		t.inputsys.keyreturn = keyreturn;
		entitytype& ee = t.entityelement[ e ];
		sprintf_s( pResult, resultSize, "OK: SPLINE_ENTERSNAP e=%d before=%.2f after=%.2f terrain=%.2f floor=%.2f at %.0f,%.0f %.40s", e, before, ee.y,
			spline_terrainheight( ee.x, ee.z ), spline_floorheight( ee.x, ee.z ), ee.x, ee.z, ee.eleprof.name_s.Get() );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_LIST" ) == 0 )
	{
		// a line each: index, kind (0 a line, 1 a road, 2 a river), nodes, baked texels, placed entities, the middle node's
		// position on the ground, and the name
		int len = sprintf_s( pResult, resultSize, "OK: %d splines E=%.0f", (int)g_Splines.size(), GGTerrain::GGTerrain_GetEditableSize() );
		for ( int si = 0; si < (int)g_Splines.size() && len > 0 && len < resultSize - 200; si++ )
		{
			const sSpline& s = g_Splines[ si ];
			float x = 0, z = 0;
			if ( !s.nodes.empty() ) { x = s.nodes[ s.nodes.size() / 2 ].x; z = s.nodes[ s.nodes.size() / 2 ].z; }
			const int n = sprintf_s( pResult + len, resultSize - len, "\n%d kind=%d nodes=%d baked=%d placed=%d mid=%.0f,%.0f,%.0f name=%.40s",
				si, s.kind, (int)s.nodes.size(), (int)s.baked.size(), (int)s.placed.size(), x, spline_groundy( x, z ), z, s.name );
			if ( n <= 0 ) break;
			len += n;
		}
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_EDIT" ) == 0 )
	{
		const bool bOn = !pArg || !pArg[0] || atoi( pArg ) != 0;
		if ( bOn )
		{
			extern bool bTerrain_Tools_Window;
			t.grideditselect = 0;
			bTerrain_Tools_Window = true;
		}
		g_iSplineHarnessOpen = bOn ? 1 : 2;
		sprintf_s( pResult, resultSize, "OK: SPLINE_EDIT %d (the panel takes it on its next frame)", bOn ? 1 : 0 );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_UNBAKE" ) == 0 || _stricmp( pCmd, "SPLINE_REBAKE" ) == 0 )
	{
		if ( !GGTerrain::GGTerrain_IsReady() )
		{
			sprintf_s( pResult, resultSize, "FAIL: %s: the terrain is not ready", pCmd );
			return true;
		}
		std::vector<char> in( g_Splines.size(), 1 );
		if ( _stricmp( pCmd, "SPLINE_UNBAKE" ) == 0 )
		{
			float bounds[4] = { FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX };
			for ( int si = (int)g_Splines.size() - 1; si >= 0; si-- ) spline_restore( g_Splines[ si ], bounds );
			spline_refresh( bounds );
		}
		else
		{
			spline_bakegroup( in );
		}
		spline_harnessinfo( info, sizeof(info) );
		sprintf_s( pResult, resultSize, "OK: %s %s", pCmd, info );
		return true;
	}
	if ( _stricmp( pCmd, "SPLINE_DUMPMAPS" ) == 0 )
	{
		if ( !pArg || !pArg[0] )
		{
			sprintf_s( pResult, resultSize, "FAIL: SPLINE_DUMPMAPS <path>" );
			return true;
		}
		const size_t n = (size_t)SPLINE_MAP_SIZE * SPLINE_MAP_SIZE;
		char path[ MAX_PATH ];
		int written = 0;
		sprintf_s( path, MAX_PATH, "%s.height", pArg ); written += spline_harnesswrite( path, GGTerrain::GGTerrain_GetHeightEditMap(), n * sizeof(float) ) ? 1 : 0;
		sprintf_s( path, MAX_PATH, "%s.type", pArg ); written += spline_harnesswrite( path, GGTerrain::GGTerrain_GetHeightEditTypeMap(), n ) ? 1 : 0;
		sprintf_s( path, MAX_PATH, "%s.material", pArg ); written += spline_harnesswrite( path, GGTerrain::GGTerrain_GetMaterialMap(), n ) ? 1 : 0;
		sprintf_s( path, MAX_PATH, "%s.grass", pArg ); written += spline_harnesswrite( path, GGGrass::GGGrass_GetGrassMap(), n ) ? 1 : 0;
		spline_harnessinfo( info, sizeof(info) );
		sprintf_s( pResult, resultSize, "%s: SPLINE_DUMPMAPS %d of 4 written %s", written == 4 ? "OK" : "FAIL", written, info );
		return true;
	}
	return false;
}
