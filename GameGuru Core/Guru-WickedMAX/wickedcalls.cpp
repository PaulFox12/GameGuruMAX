//
// Wicked Calls - place Wicked commands here so can compile (cannot call from old graphics engine modules, conflicts with its own data types)
//
// 
// Includes
#include "stdafx.h"
#include "wickedcalls.h"
#include <atomic>
#include <mutex>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#include <vector>
#include <unordered_map>
#include <unordered_set>

#include "..\Dark Basic Pro SDK\Shared\Objects\CObjectManagerWicked.h"
#include "M-Entity.h"
#include "CFileC.h"
#include "CImageC.h"
#include "CCameraC.h"

#include "master.h"
extern Master master;

#include "GGTerrain/GGTerrain.h"
#include "GGTerrain/GGGrass.h"
#include "GGTerrain/GGTrees.h"
#include "gameguru.h"

// OPTICK Performance
#ifdef OPTICK_ENABLE
#include "optick.h"
#endif

#define ONLY_USE_OUTLINE_HIGHLIGHT
#define MATCHCLASSICROTATION

enum EDITORSTENCILREF
{
	EDITORSTENCILREF_CLEAR = 0x00,
	EDITORSTENCILREF_HIGHLIGHT_OBJECT = 0x01,
	EDITORSTENCILREF_HIGHLIGHT_MATERIAL = 0x02,
	EDITORSTENCILREF_HIGHLIGHT_OBJECT_RED = 0x03,
	EDITORSTENCILREF_HIGHLIGHT_OBJECT_BLUE = 0x04,
	EDITORSTENCILREF_LAST = 0x0F,
};

// Prototypes
void CameraAnglesFromMatrix(GGMATRIX* pmatMatrix, GGVECTOR3* pVecAngles);
void WickedCall_DrawObjctBox(sObject* pObject, XMFLOAT4 color, bool bThickLine = false, bool ForceBox = false);
bool bUseEditorOutlineSelection(void);
DARKSDK_DLL int ObjectExist(int iID);
void* GetObjectsInternalData(int iID);
int iGetgrideditselect(void);

// Name spaces
using namespace std;
using namespace wiGraphics;
using namespace wiScene;
using namespace wiECS;

// Helps with CRASH LOG collection
thread_local char g_CrashContext[1024];

// Object loading structure
struct WickedLoaderState
{
	Scene* scene;
	uint64_t storeMasterRootEntityIndex;
	unordered_map<int, Entity> entityMap;  // node/frame -> entity
	unordered_map<int, Entity> entityMeshMap;  // node/frame -> entity
};

// Globals
std::string g_pWickedTexturePath;
int g_iWickedLayerMaskPreference = GGRENDERLAYERS_NORMAL;
int g_iWickedLayerMaskOptionalLimb = -1;
float g_iWickedUScalePreference = 1.0f;
float g_iWickedVScalePreference = 1.0f;
bool g_bWickedCreateOnlyWhenUsed = false;
bool g_bWickedIgnoreTextureInfo = false;
bool g_bWickedUseImagePtrInsteadOfTexFile = false;
bool g_bDisplayWarnings = true;
bool g_bDisplayObjectAndLimbWarnings = true;
int g_iWickedPutInEmissiveMode = 0;
XMFLOAT4 g_lastMousePos = { 0,0,0,0 };
uint64_t g_hovered_entity = 0;
uint64_t g_selected_entity = 0;
sObject* g_selected_pobject = NULL;
sObject* g_highlight_pobject = NULL;
sObject* g_hovered_pobject = NULL;
sObject* g_ray_pobject = NULL;

uint64_t g_hovered_dot_entity = 0;
sObject* g_hovered_dot_pobject = NULL;
bool g_bhovered_dot = false;
float fLastHitPosition[4] = { 0,0,0,0 };

int g_selected_editor_objectID = 0;
sObject* g_selected_editor_object = NULL;
XMFLOAT4 g_selected_editor_color = XMFLOAT4(0.25f, 1.0f, 0.25f, 0.5f);

std::vector<int> g_ObjectHighlightList;

// stores original resolution of editor when enter VR, as need to restore it after VR
int g_iStoreRenderResolutionWidth = -1;
int g_iStoreRenderResolutionHeight = -1;
float fLODMultiplier = 1.0f;


bool g_bLightShaftState = true;
bool g_bLensFlareState = true;
void SetLightShaftState(bool bState);
bool GetLightShaftState(void);
bool GetLensFlareState();
void SetLensFlareState(bool bState);

extern CObjectManager m_ObjectManager;
extern LPGGIMMEDIATECONTEXT m_pImmediateContext;
extern wiSprite* pboundbox[4];
extern Entity g_entityCameraLight;
extern Entity g_entityThumbLight;
extern Entity g_entityThumbLight2;
extern Entity g_entitySunLight;
extern Entity g_weatherEntityID;
extern bool bImGuiGotFocus;
extern bool bProceduralLevel;
extern bool bImGuiInTestGame;
bool bRenderTargetHasFocus = false;

float fWickedMaxCenterTest = 0.0f;
uint32_t iCulledPointShadows = 0;
uint32_t iCulledSpotShadows = 0;
uint32_t iCulledAnimations = 0;
uint32_t iRenderedPointShadows = 0;
uint32_t iRenderedSpotShadows = 0;

bool bEnable30FpsAnimations = false;
bool bEnableTerrainChunkCulling = true;
bool bEnablePointShadowCulling = true;
bool bEnableDelayPointShadow = false;
float pointShadowScaler = 1.0f;
bool bEnableSpotShadowCulling = true;
bool bEnableObjectCulling = true;
bool bEnableAnimationCulling = true;
bool bShadowsInFrontTakesPriority = false;
// GG: point and spot lights farther than this from the camera, their range included, are left out of the frame (0 none;
// Lua's SetLightMaxDistance)
float g_fLightMaxDistance = 0.0f;

bool bShadowsLowestLOD = false;
bool bProbesLowestLOD = false;
bool bRaycastLowestLOD = false;
bool bPhysicsLowestLOD = false;
bool bThreadedPhysics = false;
bool bHideWeapons = false;
bool bHideWeaponsMuzzle = false;
bool bHideWeaponsSmoke = false;
bool bReflectionsLowestLOD = false;
int iTracerPosition = 0;
int iEnterGodMode = 0;
bool bTmpTesting = false;

float fWickedCallShadowFarPlane = DEFAULT_FAR_PLANE;
// the sun's shadow cascades in use (1 to 5) and the view depths the first four end at (wiRenderer; SetShadowCascades)
uint32_t g_iWickedShadowCascades = 5;
float g_fWickedShadowSplits[4] = { 380.0f, 950.0f, 7500.0f, 30000.0f };
// the shadow job waits for the frame set up and prepass jobs with delayed shadows off too (RenderPath3D; SetShadowJobWait)
bool g_bShadowJobWaits = false;


// Image Management
std::vector<sImageList> g_imageList;
std::string g_rootFolder;

void WickedCall_InitImageManagement(LPSTR pRootFolder)
{
	// clear image list
	g_imageList.clear();
	g_rootFolder = pRootFolder;
}

void WickedCall_FreeImage_By_MasterID(uint32_t masterid)
{
	for (int i = 0; i < g_imageList.size(); i++)
	{
		sImageList* pImage = &g_imageList[i];
		if (pImage->MasterObject == masterid)
		{
			WickedCall_FreeImage(pImage);
		}
	}
}

void WickedCall_FreeImage(sImageList* pImage)
{
	if ( pImage )
	{
		if (pImage->pName)
		{
			// first release wicked resource (turns out it maintains a list referenced by name)
			char pRealNameToDeleteFromWickedResource[MAX_PATH];
			strcpy(pRealNameToDeleteFromWickedResource, pImage->pName);
			GG_GetRealPath(pRealNameToDeleteFromWickedResource, 0);
			wiResourceManager::FreeResource(pRealNameToDeleteFromWickedResource);

			// and then the string holding the name
			delete pImage->pName;
			pImage->pName = NULL;
		}
		if (pImage->image != NULL)
		{
			// free wicked resource
			//wiResourceManager::Clear() <-- clears everything!!
			//pImage->image.swap(); what frees all resources created with the wiResourceManager::Load call?
			pImage->image = NULL;
			pImage->MasterObject = 0;
		}
	}
}

void WickedCall_FreeAllImagesOfType(eImageResType eType)
{
	// clear all image data from list
	for (int i = 0; i < g_imageList.size(); i++)
	{
		sImageList* pImage = &g_imageList[i];
		if ( pImage->eType == eType )
		{
			WickedCall_FreeImage(pImage);
		}
	}
}

void WickedCall_GetRelativeAfterRoot(std::string pFilename, LPSTR pFullRelativeLocationFilename)
{
	// account for current directory location (as foldera\lee.png is different than folderb\lee.png)
	char pCurrentDir[MAX_PATH];
	GetCurrentDirectoryA(MAX_PATH, pCurrentDir);
	int iChopRootFolder = strlen(g_rootFolder.c_str()) + strlen("Files\\") + 1;
	char pRelativePathAfterRoot[MAX_PATH];
	strcpy(pRelativePathAfterRoot, "");
	int iCurrentDirLength = strlen(pCurrentDir);
	if (iChopRootFolder < iCurrentDirLength)
	{
		// create new filename reference that includes the full relative location
		strcpy(pRelativePathAfterRoot, pCurrentDir + iChopRootFolder);
		strcpy(pFullRelativeLocationFilename, pRelativePathAfterRoot);
		strcat(pFullRelativeLocationFilename, "\\");
		strcat(pFullRelativeLocationFilename, pFilename.c_str());
	}
	else
	{
		// create new filename, but no additional prefix from root to the path used here
		strcpy(pFullRelativeLocationFilename, pFilename.c_str());
	}
}

int WickedCall_FindImageIndexInList(std::string pFilenameToFind, LPSTR pFullRelativeLocationFilename)
{
	// resulting image index
	int iImageIndex = -1;

	// see if this image has already been loaded
	if (pFilenameToFind.length() > 0)
	{
		char pReturnedRelativeLocationFilename[MAX_PATH];
		WickedCall_GetRelativeAfterRoot(pFilenameToFind, pReturnedRelativeLocationFilename);
		if (pFullRelativeLocationFilename) strcpy(pFullRelativeLocationFilename, pReturnedRelativeLocationFilename);
		for (int i = 0; i < g_imageList.size(); i++)
		{
			LPSTR pThisImageFilename = g_imageList[i].pName;
			if (pThisImageFilename)
			{
				if (stricmp(pThisImageFilename, pReturnedRelativeLocationFilename) == NULL)
				{
					iImageIndex = i;
					break;
				}
			}
		}
	}

	// return result
	return iImageIndex;
}
uint32_t SetMasterObject = 0;
void WickedCall_AddImageToList(std::shared_ptr<wiResource> image, eImageResType eType, std::string pFilenameRef, int iKbused)
{
	sImageList newImage;
	newImage.image = image;
	newImage.eType = eType;
	newImage.iMemUsedKB = iKbused;
	newImage.pName = new char[strlen(pFilenameRef.c_str()) + 1];
	strcpy(newImage.pName, pFilenameRef.c_str());

	//PE: Mark masterobject this image belong to.
	// > 50000 < 70000
	if(SetMasterObject > 50000 && SetMasterObject < 70000)
		newImage.MasterObject = SetMasterObject;
	else
		newImage.MasterObject = 0;

	// add loaded image to existing list slot, or add a new one
	int i = 0;
	for (; i < g_imageList.size(); i++)
	{
		if (g_imageList[i].pName == NULL)
		{
			g_imageList[i] = newImage;
			break;
		}
	}
	if (i == g_imageList.size())
		g_imageList.push_back(newImage);
}

// the spawn probe (G-Entity.cpp): named slices of a probed spawn's time, and calls counted in it
void SpawnProbe_Sub ( const char* pName );
long long SpawnProbe_CallStart ( void );
void SpawnProbe_CallEnd ( const char* pName, long long llStart );

// GG: images whose file exists but that could not be made (a block-compressed DDS whose size isn't a multiple of 4, an old
// 24-bit DDS), by name, with the file's size and time: one asked for again (every clone's materials ask) was read whole
// and failed each time; now it is skipped until its file changes, or a game starts or ends
struct sFailedImage { std::string file; uint64_t stamp; };
static std::unordered_map<std::string, sFailedImage> g_FailedImages;
static int g_iFailedImagesMode = -1;

static uint64_t WickedCall_FileStamp(const char* pFile)
{
	WIN32_FILE_ATTRIBUTE_DATA data;
	if (!GetFileAttributesExA(pFile, GetFileExInfoStandard, &data)) return 0;
	uint64_t time = ((uint64_t)data.ftLastWriteTime.dwHighDateTime << 32) | data.ftLastWriteTime.dwLowDateTime;
	uint64_t size = ((uint64_t)data.nFileSizeHigh << 32) | data.nFileSizeLow;
	return (time ^ (size * 0x9E3779B97F4A7C15ull)) | 1;
}

int total_mem_from_load = 0;
bool bCalledFromWickedLoadImage = false;
static std::shared_ptr<wiResource> WickedCall_LoadImageUncounted(std::string pFilenameToLoadIN, eImageResType eType)
{
	//PE: Prevent dublicate textures even if using different names.
	//PE: Scan all our images and make a text file including filename+CRC64 of the file.
	//PE: Load this text file into a vector.
	//PE: Find filname in vector and add the CRC64 to g_imageList when adding a image.
	//PE: Below also lookup filename CRC64 and check against the g_imageList CRC64 to also reused image.
	const int iLen = pFilenameToLoadIN.length();
	if (iLen <= 4)
		return NULL; //PE: We get this alot from DISPLACEMENTMAP ... 

	// when gdividetexturesize is 0, we are not using textures, so use a dummy texture (tests performance against using too LARGE a texture set)
	std::string pFilenameToLoad = pFilenameToLoadIN;
	if (g.gdividetexturesize == 0)
	{
		pFilenameToLoad = "editors\\gfx\\notexture.dds";
	}

	std::shared_ptr<wiResource> image = NULL;
	char pFullRelativeLocationFilename[MAX_PATH];
	int iImageIndex = WickedCall_FindImageIndexInList(pFilenameToLoad,pFullRelativeLocationFilename);
	if (iImageIndex != -1)
	{
		// found image
		image = g_imageList[iImageIndex].image;
	}
	else
	{
		// one that failed before is skipped while its file is unchanged (forgotten when a game starts or ends)
		extern int tgamesetismapeditormode;
		if (g_iFailedImagesMode != tgamesetismapeditormode)
		{
			g_FailedImages.clear();
			g_iFailedImagesMode = tgamesetismapeditormode;
		}
		auto failed = g_FailedImages.find(pFullRelativeLocationFilename);
		if (failed != g_FailedImages.end())
		{
			if (WickedCall_FileStamp(failed->second.file.c_str()) == failed->second.stamp) return NULL;
			g_FailedImages.erase(failed);
		}

		// quickly reject nonesense filenames
		char pRealFilenameToLoad[MAX_PATH];
		strcpy(pRealFilenameToLoad, pFilenameToLoad.c_str());
		if ( pRealFilenameToLoad[strlen(pRealFilenameToLoad)-1] == '\\'
		|| strnicmp ( pRealFilenameToLoad + strlen(pRealFilenameToLoad) - 5, "\\.dds", 5 ) == NULL 
		|| strnicmp ( pRealFilenameToLoad + strlen(pRealFilenameToLoad) - 5, "\\.png", 5 ) == NULL )
		{
			// is not a filename that makes sense, reject load
			return NULL;
		}

		//PE: Ignore all $NoName$_Color.png, alot of old dbo have this.
		if (iLen >= 8 && pFilenameToLoad[0] == '$' && pFilenameToLoad[7] == '$')
		{
			return NULL;
		}
		if (iLen > 18 && pFilenameToLoad[iLen-11] == '$' && pFilenameToLoad[iLen - 18] == '$')
		{
			return NULL;
		}

		bool bFound = false;
		if (t.game.gameisexe == 1)
		{
			//PE: All relative path like entitybank\tmp.dds 
			//PE: Will result in GG_GetRealPath to change to docwrite in standalone, as we only have _e_ version in standalone.
			//PE: So _e_ version in standalone is never used, prefer _e_ over docwrite.
			std::string fullName = pRealFilenameToLoad;
			std::string fileName = wiHelper::GetFileNameFromPath(fullName);
			std::string dirName = wiHelper::GetDirectoryFromPath(fullName);
			std::string codedName = dirName + "_e_" + fileName;
			char CheckFile[MAX_PATH];
			strcpy(CheckFile, codedName.c_str());
			GG_GetRealPath(CheckFile, 0);
			HANDLE hfile = GG_CreateFile(CheckFile, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
			if (hfile != INVALID_HANDLE_VALUE)
			{
				CloseHandle(hfile);
				//PE: Prefer this _e_ version.
				strcpy(pRealFilenameToLoad, CheckFile);
				bFound = true;
			}
			else
			{
				//PE: Also prefer .dds over .png here.
				const char last = CheckFile[strlen(CheckFile) - 3];
				if (last == 'p' || last == 'P') //PE: Quick png check.
				{
					CheckFile[strlen(CheckFile) - 1] = 's';
					CheckFile[strlen(CheckFile) - 2] = 'd';
					CheckFile[strlen(CheckFile) - 3] = 'd';
					HANDLE hfile = GG_CreateFile(CheckFile, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
					if (hfile != INVALID_HANDLE_VALUE)
					{
						CloseHandle(hfile);
						//PE: Prefer this _e_ version.
						strcpy(pRealFilenameToLoad, CheckFile);
						bFound = true;
					}
				}

			}
		}
		
		// first get real filename
		if(!bFound)
			GG_GetRealPath(pRealFilenameToLoad, 0);
		pFilenameToLoad = pRealFilenameToLoad;

		bool bDecrypted = false;
		char VirtualFilename[_MAX_PATH];
		strcpy(VirtualFilename, pFilenameToLoad.c_str());
		extern bool CheckForWorkshopFile(LPSTR);
		if(t.importer.importerActive == 0) //PE: Need the real texture name in importer not prefer dds (fbx can include a .png but is a dds).
			bCalledFromWickedLoadImage = true;
		CheckForWorkshopFile (VirtualFilename);
		if ( pFilenameToLoad[ pFilenameToLoad.length() - 1] != VirtualFilename[strlen(VirtualFilename) - 1])
		{
			//PE: We changed from png to prefer .dds, change extension.
			pFilenameToLoad[pFilenameToLoad.length() - 1] = VirtualFilename[strlen(VirtualFilename) - 1];
			pFilenameToLoad[pFilenameToLoad.length() - 2] = VirtualFilename[strlen(VirtualFilename) - 2];
			pFilenameToLoad[pFilenameToLoad.length() - 3] = VirtualFilename[strlen(VirtualFilename) - 3];
		}
		bCalledFromWickedLoadImage = false;
		char StampFilename[_MAX_PATH];
		strcpy(StampFilename, VirtualFilename);
		g_pGlob->Decrypt(VirtualFilename);
		bDecrypted = true;

		//PE: We are calling this very often trying to locate textures, no need to bother wicked if not exists.
		bool bFileExists = false;
		HANDLE hfile = GG_CreateFile(VirtualFilename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
		if (hfile != INVALID_HANDLE_VALUE)
		{
			CloseHandle(hfile);
			bFileExists = true;
		}
		if( bFileExists )
		{
			// if not, load it
			wiResourceManager::SetErrorCode(0);
			DARKSDK int SMEMAvailable(int iMode);
			int startmem = SMEMAvailable(1);

			// handle encrypted image files when loading
			std::vector<uint8_t> data;
			double dLoadStart = WickedCall_ProbeNow();
			if (wiHelper::FileRead(VirtualFilename, data))
			{
				uint32_t flag = 1 << 2; //IMPORT_CONVERT_TO_DDS
				image = wiResourceManager::Load(pFilenameToLoad, flag, data.data(), data.size());
				data.clear();
			}
			WickedCall_ProbeAddAnyThread(WICKEDCALL_PROBE_TEXTURE_LOAD, WickedCall_ProbeNow() - dLoadStart);
			if (image != NULL)
			{
				// add image list item
				int endmem = SMEMAvailable(1);
				total_mem_from_load += (endmem - startmem);
				WickedCall_AddImageToList(image, eType, pFullRelativeLocationFilename, (endmem - startmem));
			}
			else
			{
				// image failed to load - no need to add to list, but remembered so it isn't read again for nothing
				uint64_t stamp = WickedCall_FileStamp(StampFilename);
				if (stamp != 0)
				{
					g_FailedImages[pFullRelativeLocationFilename] = { StampFilename, stamp };
					char pMsg[MAX_PATH + 200];
					sprintf_s(pMsg, "Image could not be made, not tried again until its file changes: %s (a block-compressed DDS must be a multiple of 4 in width and height; 24-bit DDS formats are not read)", StampFilename);
					void timestampactivity(int i, char* desc_s);
					timestampactivity(0, pMsg);
				}
				if (wiResourceManager::GetErrorCode() == 1)
				{
					if (g_bDisplayWarnings)
					{
						char pFriendlyMessage[MAX_PATH];
						sprintf(pFriendlyMessage, "The DDS texture (%s) could not be loaded into MAX, likely an unknown or 24-bit format. Re-export the DDS as a 32-bit format.", pFilenameToLoad.c_str());
						MessageBoxA(NULL, pFriendlyMessage, "TinyDDS Load Failure", MB_OK);
					}
				}
			}
		}

		// and re-encrypt before proceeding
		if (bDecrypted == true)
		{
			g_pGlob->Encrypt(VirtualFilename);
		}
	}

	// return new or existing image resource
	return image;
}

// a probed spawn counts its image loads
std::shared_ptr<wiResource> WickedCall_LoadImage(std::string pFilenameToLoadIN, eImageResType eType)
{
	long long llProbe = SpawnProbe_CallStart();
	std::shared_ptr<wiResource> image = WickedCall_LoadImageUncounted(pFilenameToLoadIN, eType);
	SpawnProbe_CallEnd("image loads", llProbe);
	return image;
}

std::shared_ptr<wiResource> WickedCall_LoadImage(std::string pFilenameToLoad)
{
	return WickedCall_LoadImage(pFilenameToLoad, IMAGERES_LEVEL);
}

void WickedCall_DeleteImage(std::string pFilenameToDelete)
{
	int iImageIndex = WickedCall_FindImageIndexInList(pFilenameToDelete,NULL);
	if (iImageIndex != -1)
	{
		WickedCall_FreeImage(&g_imageList[iImageIndex]);
	}
}


// Functions
bool bNoHierarchySorting = false;
bool bUseInstancing = false;
int iUseMasterObjectID = 0;
int iCurrentObjectID = 0;
bool bNextObjectMustBeClone = false;
void WickedCall_LoadNode(sFrame* pFrame, Entity parent, Entity root, WickedLoaderState& state)
{
	// only if have a frame
	if (pFrame==NULL )
		return;

	// setup vars
	Scene& scene = *state.scene;
	Entity entity = INVALID_ENTITY;

	// the DBO mesh needs to have geometry, or not point creating object (just the entity further down)
	bool bUseFrameMatrix = true;
	sMesh* pDBOMesh = pFrame->pMesh;

	//PE: Make sure not to add more objects then needed.
	if (pDBOMesh)
	{
		pDBOMesh->pFrameAttachedTo = pFrame;
		if (pFrame->bIgnoreMesh)
		{
			pFrame->wickedobjindex = 0;
			// recurse through all frames
			if (pFrame->pChild) WickedCall_LoadNode(pFrame->pChild, entity, root, state);
			if (pFrame->pSibling) WickedCall_LoadNode(pFrame->pSibling, parent, root, state);
			return;
		}
	}

	if (pDBOMesh && pDBOMesh->dwVertexCount > 0 && pDBOMesh->iPrimitiveType == GGPT_TRIANGLELIST ) // pDBOMesh->dwIndexCount > 0 ) nned to support indexless models
	{
		// Create object to hold mesh
		entity = scene.Entity_CreateObject(pFrame->szName);
		ObjectComponent& object = *scene.objects.GetComponent(entity);

		// store object entity ID reference in frame (for later use by texture function amongst others)
		pFrame->wickedobjindex = entity;
		state.entityMeshMap[pFrame->iID] = entity;
		// assign layer to object
		wiScene::LayerComponent& layer = *scene.layers.GetComponent(entity);

		// leelee, find out why I cannot set this after object added to scene!
		if ( g_iWickedLayerMaskOptionalLimb == -1 || (g_iWickedLayerMaskOptionalLimb == pFrame->iID ) )
			layer.layerMask = g_iWickedLayerMaskPreference;
		
		// create mesh
		wiECS::Entity meshEntity;
		//PE: InstanceObject
		if (bUseInstancing && pDBOMesh->master_wickedmeshindex > 0 )
		{
			meshEntity = pDBOMesh->master_wickedmeshindex;
			pDBOMesh->bInstanced = true;
		}
		else
		{
			meshEntity = scene.Entity_CreateMesh("node_mesh");
			pDBOMesh->bInstanced = false;
		}
		wiScene::MeshComponent& mesh = *scene.meshes.GetComponent(meshEntity);
		pDBOMesh->wickedmeshindex = meshEntity;
		pDBOMesh->pFrameAttachedTo = pFrame;

		// associate mesh with object
		object.meshID = meshEntity;

		//#### PE: mesh setup start ####
		//PE: InstanceObject
		if (!(bUseInstancing && pDBOMesh->master_wickedmeshindex > 0))
		{
			// if model has no indices, assume triangles in list order
			if (pDBOMesh->dwIndexCount == 0)
			{
				// simple triangle list
				for (size_t i = 0; i < pDBOMesh->dwVertexCount; i += 3)
				{
					mesh.indices.push_back(i + 0);
					mesh.indices.push_back(i + 2);
					mesh.indices.push_back(i + 1);
				}
			}
			else
			{
				// go through all indices and copy to created mesh
				for (size_t i = 0; i < pDBOMesh->dwIndexCount; i += 3)
				{
					mesh.indices.push_back(pDBOMesh->pIndices[i + 0]);
					mesh.indices.push_back(pDBOMesh->pIndices[i + 2]);
					mesh.indices.push_back(pDBOMesh->pIndices[i + 1]);
				}
			}

			//TODO:
			//PE: IF (pDBOMesh->dwBoneCount > 0)
			//PE: And pMesh->dwFVF!=0 (dwFVF already set in dbo).
			//PE: Then we must support dwTU[3] and dwTU[4] 
			//PE: as wicked SkinVertex requere vertex_boneindices,vertex_boneweights to match vertex_positions .size.
			//PE: If not we get a crash in wicked "Pick" function.

			// if loaded as a DBO, the vertex format may not include weights and indices for the bone animation,
			// so apply those now to ensure all bone based meshes can be animated by wicked engine
			sOffsetMap offsetMap;
			GetFVFOffsetMapFixedForBones(pDBOMesh, &offsetMap);
			if (pDBOMesh->dwBoneCount > 0)
			{
				GetFVFOffsetMapFixedForBones(pDBOMesh, &offsetMap);
				if (offsetMap.dwTU[3] == 0 || offsetMap.dwTU[4] == 0)
				{
					// generate a new mesh that only includes pos, normal, textureUV0, bone indices and weights
					bool bGenerateNormals = true, bUsesTangents = false, bUsesBinormals = false, bUsesDiffuse = false, bUsesBoneData = true, bDoNotGenerateExtraData = false;
					GenerateExtraDataForMeshEx(pDBOMesh, bGenerateNormals, bUsesTangents, bUsesBinormals, bUsesDiffuse, bUsesBoneData, bDoNotGenerateExtraData);
					pDBOMesh->dwFVF = 0; // strangely this was not done in above function, but done here to avoid issues with legacy functionality
					GetFVFOffsetMapFixedForBones(pDBOMesh, &offsetMap);
				}
			}

			// flag to adjust mesh using transform provided (not all models require this)
			GGMATRIX* pmatMeshTransform = NULL;
			bool bTransformMeshByTransformProvided = false;
			//bool bOnlyTransformMeshIfHaveNoParent = false;
			//if (pFrame->pParent == NULL) bOnlyTransformMeshIfHaveNoParent = true; // the logic being all DBOs require this if the mesh has no parent frame?!?!
			//if ( pDBOMesh->dwBoneCount > 0 && bOnlyTransformMeshIfHaveNoParent == true )
			if (pDBOMesh->dwBoneCount > 0 && bTransformMeshByTransformProvided == true)
			{
				float fDet = 0.0f;
				GGMATRIX matInverseMeshTransform;
				GGMatrixInverse(&matInverseMeshTransform, &fDet, &pFrame->matOriginal);
				pmatMeshTransform = &matInverseMeshTransform;
			}
			else
			{
				GGMATRIX matIdentityTransform;
				GGMatrixIdentity(&matIdentityTransform);
				pmatMeshTransform = &matIdentityTransform;
			}

			// scan DBO for offsets to required mesh data
			for (size_t v = 0; v < pDBOMesh->dwVertexCount; v++)
			{
				if (offsetMap.dwZ > 0)
				{
					XMFLOAT3 pos = XMFLOAT3(0, 0, 0);
					GGVECTOR3 vecPos = *(GGVECTOR3*)((float*)pDBOMesh->pVertexData + offsetMap.dwX + (offsetMap.dwSize * v));
					GGVec3TransformCoord(&vecPos, &vecPos, pmatMeshTransform);
					pos.x = vecPos.x;
					pos.y = vecPos.y;
					pos.z = vecPos.z;
					mesh.vertex_positions.push_back(pos);
				}
				if (offsetMap.dwNZ > 0)
				{
					XMFLOAT3 nor = XMFLOAT3(0, 0, 0);
					GGVECTOR3 vecNorm = *(GGVECTOR3*)((float*)pDBOMesh->pVertexData + offsetMap.dwNX + (offsetMap.dwSize * v));
					GGVec3TransformNormal(&vecNorm, &vecNorm, pmatMeshTransform);
					nor.x = vecNorm.x;
					nor.y = vecNorm.y;
					nor.z = vecNorm.z;
					mesh.vertex_normals.push_back(nor);
				}
				if (offsetMap.dwDiffuse > 0)
				{
					//PE Wicked: Alpha , Blue , green , red
					#define GGCOLOR_ABGR(r,g,b,a) ((GGCOLOR)((((a)&0xff)<<24)|(((b)&0xff)<<16)|(((g)&0xff)<<8)|((r)&0xff)))
					DWORD color = *(DWORD*)((DWORD*)pDBOMesh->pVertexData + offsetMap.dwDiffuse + (offsetMap.dwSize * v));
					int r = (int)((color & 0x00FF0000) >> 16);
					int g = (int)((color & 0x0000FF00) >> 8);
					int b = (int)((color & 0x000000FF));
					int a = (int)((color & 0xFF000000) >> 24);
					color = GGCOLOR_ABGR(r, g, b, a);
					mesh.vertex_colors.push_back(color);
				}
				if (offsetMap.dwTU[2] > 0)
				{
					XMFLOAT4 tan = XMFLOAT4(0, 0, 0, 0);
					GGVECTOR3 vecTangent = *(GGVECTOR3*)((float*)pDBOMesh->pVertexData + offsetMap.dwTU[2] + (offsetMap.dwSize * v));
					GGVec3TransformNormal(&vecTangent, &vecTangent, pmatMeshTransform);
					tan.x = vecTangent.x;
					tan.y = vecTangent.y;
					tan.z = vecTangent.z;
					mesh.vertex_tangents.push_back(tan);
				}
				if (offsetMap.dwTU[0] > 0)
				{
					XMFLOAT2 tex = XMFLOAT2(0, 0);
					tex.x = *(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwTU[0] + (offsetMap.dwSize * v));
					tex.y = *(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwTV[0] + (offsetMap.dwSize * v));
					tex.x *= g_iWickedUScalePreference;
					tex.y *= g_iWickedVScalePreference;
					mesh.vertex_uvset_0.push_back(tex);
				}
				if (offsetMap.dwTU[3] > 0)
				{
					XMFLOAT4 boneweights = XMFLOAT4(0, 0, 0, 0);
					boneweights.x = *(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwTU[3] + (offsetMap.dwSize * v));
					boneweights.y = *(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwTV[3] + (offsetMap.dwSize * v));
					boneweights.z = *(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwTZ[3] + (offsetMap.dwSize * v));
					boneweights.w = *(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwTW[3] + (offsetMap.dwSize * v));
					mesh.vertex_boneweights.push_back(boneweights);
				}
				if (offsetMap.dwTU[4] > 0)
				{
					XMUINT4 boneindices = XMUINT4(0, 0, 0, 0);
					boneindices.x = (int)*(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwTU[4] + (offsetMap.dwSize * v));
					boneindices.y = (int)*(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwTV[4] + (offsetMap.dwSize * v));
					boneindices.z = (int)*(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwTZ[4] + (offsetMap.dwSize * v));
					boneindices.w = (int)*(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwTW[4] + (offsetMap.dwSize * v));
					mesh.vertex_boneindices.push_back(boneindices);
				}
			}

			// apply material to mesh
			mesh.subsets.push_back(wiScene::MeshComponent::MeshSubset());
			mesh.subsets.back().materialID = pDBOMesh->wickedmaterialindex;
			mesh.subsets.back().indexOffset = 0;
			mesh.subsets.back().indexCount = (uint32_t)mesh.indices.size();
			mesh.subsets.back().active = true;

			mesh.lodlevels = 0; //PE: NEWLOD
			if (pDBOMesh->dwIndexCountLOD1 > 0)
			{
				mesh.lodlevels = 1;
				mesh.subsets.push_back(wiScene::MeshComponent::MeshSubset());
				mesh.subsets.back().materialID = pDBOMesh->wickedmaterialindex;
				mesh.subsets.back().indexOffset = mesh.indices.size();
				mesh.subsets.back().indexCount = pDBOMesh->dwIndexCountLOD1;
				mesh.subsets.back().active = false;

				for (size_t i = 0; i < pDBOMesh->dwIndexCountLOD1; i += 3)
				{
					mesh.indices.push_back(pDBOMesh->pIndicesLOD1[i + 0]);
					mesh.indices.push_back(pDBOMesh->pIndicesLOD1[i + 2]);
					mesh.indices.push_back(pDBOMesh->pIndicesLOD1[i + 1]);
				}
			}
			if (pDBOMesh->dwIndexCountLOD2 > 0)
			{
				mesh.lodlevels = 2;
				mesh.subsets.push_back(wiScene::MeshComponent::MeshSubset());
				mesh.subsets.back().materialID = pDBOMesh->wickedmaterialindex;
				mesh.subsets.back().indexOffset = mesh.indices.size();
				mesh.subsets.back().indexCount = pDBOMesh->dwIndexCountLOD2;
				mesh.subsets.back().active = false;

				for (size_t i = 0; i < pDBOMesh->dwIndexCountLOD2; i += 3)
				{
					mesh.indices.push_back(pDBOMesh->pIndicesLOD2[i + 0]);
					mesh.indices.push_back(pDBOMesh->pIndicesLOD2[i + 2]);
					mesh.indices.push_back(pDBOMesh->pIndicesLOD2[i + 1]);
				}
			}
			if (pDBOMesh->dwIndexCountLOD3 > 0)
			{
				mesh.lodlevels = 3;
				mesh.subsets.push_back(wiScene::MeshComponent::MeshSubset());
				mesh.subsets.back().materialID = pDBOMesh->wickedmaterialindex;
				mesh.subsets.back().indexOffset = mesh.indices.size();
				mesh.subsets.back().indexCount = pDBOMesh->dwIndexCountLOD3;
				mesh.subsets.back().active = false;

				for (size_t i = 0; i < pDBOMesh->dwIndexCountLOD3; i += 3)
				{
					mesh.indices.push_back(pDBOMesh->pIndicesLOD3[i + 0]);
					mesh.indices.push_back(pDBOMesh->pIndicesLOD3[i + 2]);
					mesh.indices.push_back(pDBOMesh->pIndicesLOD3[i + 1]);
				}
			}
			// the LODs' outline errors (DBO block 506), so they switch by their error on screen (wiScene::gg_lod_pixel_budget)
			for (int e = 0; e < 3; e++) mesh.gg_lod_error[e] = pDBOMesh->fLODError[e];

			#ifdef PICKBVHTHREADED
			#define MAX_SUBAABB 16
			bool bCanUseBVH = true;
			if(pDBOMesh->dwBoneCount > 0)
				bCanUseBVH = false;
			if(mesh.indices.size() < 16)
				bCanUseBVH = false;

			//PE: Instanced object use master mesh so also need 50000
			if (MAX_SUBAABB > 0 && bCanUseBVH && iCurrentObjectID > 50000 && iCurrentObjectID < 90000) //70000
			{
				//PE: Add BVH subAABBs too all subsets including lods.
				for (auto& subset : mesh.subsets)
				{
					subset.subAABBactive = true;
					subset.usedAABB = MAX_SUBAABB;

					const size_t totalIndexCount = subset.indexCount;

					const size_t totalTriangleCount = totalIndexCount / 3;
					const size_t trianglesPerAABB = totalTriangleCount / MAX_SUBAABB;
					const size_t remainderTriangles = totalTriangleCount % MAX_SUBAABB;

					size_t currentOffset = subset.indexOffset;

					for (size_t i = 0; i < MAX_SUBAABB; ++i)
					{
						size_t currentTriangleCount = trianglesPerAABB;

						if (i == MAX_SUBAABB - 1)
						{
							currentTriangleCount += remainderTriangles;
						}

						subset.subAABB_index_offset[i] = currentOffset;
						subset.subAABB_index_count[i] = currentTriangleCount * 3;

						if (subset.subAABB_index_count[i] > 0)
						{
							AABB currentAABB;

							for (size_t j = 0; j < subset.subAABB_index_count[i]; j += 3)
							{
								const uint32_t i0 = mesh.indices[currentOffset + j];
								const uint32_t i1 = mesh.indices[currentOffset + j + 1];
								const uint32_t i2 = mesh.indices[currentOffset + j + 2];

								const XMFLOAT3& p0 = mesh.vertex_positions[i0];
								const XMFLOAT3& p1 = mesh.vertex_positions[i1];
								const XMFLOAT3& p2 = mesh.vertex_positions[i2];

								const XMFLOAT3 minPos = {
									min(p0.x, min(p1.x, p2.x)),
									min(p0.y, min(p1.y, p2.y)),
									min(p0.z, min(p1.z, p2.z))
								};
								const XMFLOAT3 maxPos = {
									max(p0.x, max(p1.x, p2.x)),
									max(p0.y, max(p1.y, p2.y)),
									max(p0.z, max(p1.z, p2.z))
								};
								const AABB triangleAABB(minPos, maxPos);

								currentAABB = currentAABB.Merge(currentAABB,triangleAABB);
							}
							subset.subAABB[i] = currentAABB;
						}
						currentOffset += subset.subAABB_index_count[i];
					}
				}
			}
			else
			#endif
			{
				for (auto& subset : mesh.subsets)
				{
					subset.subAABBactive = false;
					subset.usedAABB = 0;

					for (size_t i = 0; i < MAX_SUBAABB; ++i)
					{
						subset.subAABB_index_offset[i] = 0;
						subset.subAABB_index_count[i] = 0;
					}
				}
			}

			// LB: ensure culling mode is set for mesh
			if (pDBOMesh->bCull == false)
				mesh.SetDoubleSided(true);
			else
				mesh.SetDoubleSided(false);

			// LB: default render distance bias is zero
			float fRenderOrderBias = 0.0f;
			WickedCall_SetRenderOrderBias(pDBOMesh, fRenderOrderBias);

			// if this mesh is associated with bones, must be added to Wicked armature
			// some bones exist in DBO that have no bine weights or indices, so ignore those (Uzi HUD)
			if (pDBOMesh->dwBoneCount > 0 && mesh.vertex_boneindices.size() > 0)
			{
				// we need one armature per 'mesh with bones' (as bone count differs for each mesh)
				if (pDBOMesh->wickedarmatureindex == 0)
				{
					// create armature to hold framework for bones and animation
					Entity armatureEntity = CreateEntity();
					scene.names.Create(armatureEntity) = "Armature";
					scene.layers.Create(armatureEntity);
					scene.transforms.Create(armatureEntity);
					ArmatureComponent& armature = scene.armatures.Create(armatureEntity);
					// calculate the inverse bone matrices for each bone (to transform the pose world matrix to the bone local space)
					armature.inverseBindMatrices.resize(pDBOMesh->dwBoneCount);
					for (int iB = 0; iB < pDBOMesh->dwBoneCount; iB++)
					{
						XMFLOAT4X4 inverseBindMatrixForFrame;
						sBone* pBone = &pDBOMesh->pBones[iB];
						GGMATRIX matBind;
						matBind = pBone->matTranslation;
						inverseBindMatrixForFrame._11 = matBind._11;
						inverseBindMatrixForFrame._12 = matBind._12;
						inverseBindMatrixForFrame._13 = matBind._13;
						inverseBindMatrixForFrame._14 = matBind._14;
						inverseBindMatrixForFrame._21 = matBind._21;
						inverseBindMatrixForFrame._22 = matBind._22;
						inverseBindMatrixForFrame._23 = matBind._23;
						inverseBindMatrixForFrame._24 = matBind._24;
						inverseBindMatrixForFrame._31 = matBind._31;
						inverseBindMatrixForFrame._32 = matBind._32;
						inverseBindMatrixForFrame._33 = matBind._33;
						inverseBindMatrixForFrame._34 = matBind._34;
						inverseBindMatrixForFrame._41 = matBind._41;
						inverseBindMatrixForFrame._42 = matBind._42;
						inverseBindMatrixForFrame._43 = matBind._43;
						inverseBindMatrixForFrame._44 = matBind._44;
						armature.inverseBindMatrices[iB] = inverseBindMatrixForFrame;
					}
					pFrame->pMesh->wickedarmatureindex = armatureEntity;
				}

				// This node is an armature (a frame which contains a bone animatable mesh)
				mesh.armatureID = pFrame->pMesh->wickedarmatureindex;

				// ensure animated mesh frame cannot interfere with transform of armature
				// The object component will use an identity transform but will be parented to the armature
				// so possible animating entity becomes child of armature
				// LB: this was the original, and together with restoring the entity to parent attachment, fixes geometry corruptions!
				//PE: Test now always do no sorting, should speed up everything :)
				//PE: Still need sorting for gun to appear , even with DisableObjectZDepth ? need more testing before disable sorting for everything.
				//if(bNoHierarchySorting)
				//	scene.Component_Attach(mesh.armatureID, entity, true);
				//else
				//  scene.Component_Attach_Sort(mesh.armatureID, entity, true);
				//LB: Had to restore older system to correct disappearing weapons, switchs and many animating objects
				scene.Component_Attach(mesh.armatureID, entity, true);

				// for frames with a mesh, ignore the matOriginal transform (see above for mesh transform)
				bUseFrameMatrix = false;
			}

			// a probed spawn's slices: the vertices copied above, then the render data, apart for a mesh with no tangents
			// (the render data makes them)
			SpawnProbe_Sub("load node: vertices");
			const bool bProbeNoTangents = mesh.vertex_tangents.empty();

			// now create the internals for this mesh
			mesh.CreateRenderData();
			SpawnProbe_Sub(bProbeNoTangents ? "load node: render data, tangents made" : "load node: render data");
		}
		//#### PE: mesh setup end ####
	}
	else
	{
		// if no mesh, just frame, then create entity to hold frame name
		if (entity == INVALID_ENTITY)
		{
			entity = CreateEntity();
			scene.transforms.Create(entity);
			scene.names.Create(entity) = pFrame->szName;
			pFrame->wickedobjindex = entity;
		}
	}

	// store 'frame' entity ID
	state.entityMap[pFrame->iID] = entity;

	// copy the transform from the frame to the scene entity transform
	TransformComponent& transform = *scene.transforms.GetComponent(entity);
	transform.scale_local = XMFLOAT3(1, 1, 1);
	transform.rotation_local = XMFLOAT4(0, 0, 0, 0);
	transform.translation_local = XMFLOAT3(0,0,0);
	if (bUseFrameMatrix == true)
	{
		GGMATRIX nodematrix = pFrame->matOriginal;
		transform.world._11 = nodematrix._11;
		transform.world._12 = nodematrix._12;
		transform.world._13 = nodematrix._13;
		transform.world._14 = nodematrix._14;
		transform.world._21 = nodematrix._21;
		transform.world._22 = nodematrix._22;
		transform.world._23 = nodematrix._23;
		transform.world._24 = nodematrix._24;
		transform.world._31 = nodematrix._31;
		transform.world._32 = nodematrix._32;
		transform.world._33 = nodematrix._33;
		transform.world._34 = nodematrix._34;
		transform.world._41 = nodematrix._41;
		transform.world._42 = nodematrix._42;
		transform.world._43 = nodematrix._43;
		transform.world._44 = nodematrix._44;
		transform.ApplyTransform();
	}
	transform.UpdateTransform();
	
	// attach entity to its parent
	// LB: this needed to be added to restore original system so DBO/CC characters are not geometry corrupted
	if (parent != INVALID_ENTITY) scene.Component_Attach(entity, parent, true);

	// recurse through all frames
	if (pFrame->pChild) WickedCall_LoadNode(pFrame->pChild, entity, root, state);
	if (pFrame->pSibling) WickedCall_LoadNode(pFrame->pSibling, parent, root, state);
}


// Animation key data shared between a template and its clones (CloneObject's shared mode): the holders of each data
// entity that has more than one; a data entity not listed has a single holder
static std::unordered_map<Entity, int> g_AnimDataHolders;
static std::unordered_set<sObject*> g_AnimOwnBuild;
static std::unordered_map<sObject*, std::string> g_AnimShareKey;
static std::unordered_map<std::string, sObject*> g_AnimProvider;
int g_iAnimSharedBuilds = 0;
// why a clone built its own animation: 0 not a shared clone, 1 its source has no load state, 2 the source's animation not
// built, 3 the source's animation empty, 4 matrix keys, 5 the animations don't pair up, 6 a bone not found, 7 a sampler
// index, 8 key data missing, 9 its animations were replaced, 10 replaced from a file no clone provides yet
int g_iAnimShareMiss[11] = { 0 };

static void WickedCall_AnimDataAddHolder(Entity data)
{
	auto it = g_AnimDataHolders.find(data);
	if (it == g_AnimDataHolders.end())
		g_AnimDataHolders[data] = 2;
	else
		it->second++;
}

// an animation lets go of a key data entity: true when it was the last holder, so the data is to be removed
bool WickedCall_AnimDataRelease(Entity data)
{
	auto it = g_AnimDataHolders.find(data);
	if (it == g_AnimDataHolders.end())
		return true;
	if (--it->second <= 1)
		g_AnimDataHolders.erase(it);
	return false;
}

void WickedCall_AnimMarkOwnBuild(sObject* pObject)
{
	if (pObject) g_AnimOwnBuild.insert(pObject);
}

static void WickedCall_AnimForgetProvider(sObject* pObject)
{
	for (auto it = g_AnimProvider.begin(); it != g_AnimProvider.end(); )
	{
		if (it->second == pObject) it = g_AnimProvider.erase(it); else ++it;
	}
}

// a set of animations was loaded into the object from pFile from frame iFrameStart (0 replaced them): a shared clone so
// made is keyed by its source and the file, and the first one built provides its animation to the next
void WickedCall_AnimSetReplaced(sObject* pObject, const char* pFile, int iFrameStart)
{
	if (!pObject) return;
	WickedCall_AnimForgetProvider(pObject);
	auto it = g_AnimShareKey.find(pObject);
	if (iFrameStart != 0 || !pObject->pObjectDependency || !pFile)
	{
		if (it != g_AnimShareKey.end()) g_AnimShareKey.erase(it);
		return;
	}
	std::string key = std::to_string((int)pObject->pObjectDependency->dwObjectNumber) + "|";
	for (const char* p = pFile; *p; p++) key += (char)tolower((unsigned char)*p);
	g_AnimShareKey[pObject] = key;
}

void WickedCall_AnimForgetObject(sObject* pObject)
{
	g_AnimOwnBuild.erase(pObject);
	g_AnimShareKey.erase(pObject);
	WickedCall_AnimForgetProvider(pObject);
}

static void WickedCall_AnimMaybeProvide(sObject* pObject)
{
	auto it = g_AnimShareKey.find(pObject);
	if (it == g_AnimShareKey.end() || !pObject->wickedloaderstateptr) return;
	if (g_AnimProvider.find(it->second) == g_AnimProvider.end())
		g_AnimProvider[it->second] = pObject;
}

// a clone made sharing its source takes its source's built animation instead of building its own from its copy of the keys:
// the same key data entities, its channels pointed at its own bones by frame. False, and nothing changed, unless the two
// pair up exactly
static bool WickedCall_ShareSourceAnimations(sObject* pObject, WickedLoaderState* pstate, AnimationComponent& anim)
{
	sObject* pSource = pObject->pObjectDependency;
	if (!pSource) { g_iAnimShareMiss[0]++; return false; }
	auto key = g_AnimShareKey.find(pObject);
	if (key != g_AnimShareKey.end())
	{
		auto provider = g_AnimProvider.find(key->second);
		if (provider == g_AnimProvider.end() || provider->second == pObject) { g_iAnimShareMiss[10]++; return false; }
		pSource = provider->second;
	}
	else if (g_AnimOwnBuild.count(pObject)) { g_iAnimShareMiss[9]++; return false; }
	if (!pstate || !pSource->pAnimationSet || !pSource->wickedloaderstateptr) { g_iAnimShareMiss[1]++; return false; }
	if (pSource->pAnimationSet->wickedanimentityindex == 0) { g_iAnimShareMiss[2]++; return false; }
	wiScene::Scene& scene = wiScene::GetScene();
	AnimationComponent* src = scene.animations.GetComponent(pSource->pAnimationSet->wickedanimentityindex);
	if (!src || src->samplers.empty() || src->channels.empty()) { g_iAnimShareMiss[3]++; return false; }

	sAnimation* pAnim = pObject->pAnimationSet->pAnimation;
	sAnimation* pSrcAnim = pSource->pAnimationSet->pAnimation;
	while (pAnim && pSrcAnim)
	{
		if (pAnim->dwNumMatrixKeys > 0) { g_iAnimShareMiss[4]++; return false; }
		pAnim = pAnim->pNext;
		pSrcAnim = pSrcAnim->pNext;
	}
	if (pAnim || pSrcAnim) { g_iAnimShareMiss[5]++; return false; }

	WickedLoaderState* srcState = (WickedLoaderState*)pSource->wickedloaderstateptr;
	unordered_map<Entity, int> frameOfEntity;
	for (const auto& p : srcState->entityMap) frameOfEntity[p.second] = p.first;
	std::vector<AnimationComponent::AnimationChannel> channels = src->channels;
	for (AnimationComponent::AnimationChannel& channel : channels)
	{
		auto f = frameOfEntity.find(channel.target);
		if (f == frameOfEntity.end()) { g_iAnimShareMiss[6]++; return false; }
		auto e = pstate->entityMap.find(f->second);
		if (e == pstate->entityMap.end() || e->second == INVALID_ENTITY) { g_iAnimShareMiss[6]++; return false; }
		channel.target = e->second;
		if (channel.samplerIndex < 0 || channel.samplerIndex >= (int)src->samplers.size()) { g_iAnimShareMiss[7]++; return false; }
	}

	// this Wicked makes a sampler's key data entity when the animation first plays unculled, so a hidden template may not
	// have them yet: made here as it would
	for (AnimationComponent::AnimationSampler& sampler : src->samplers)
	{
		if (sampler.data == INVALID_ENTITY && !sampler.backwards_compatibility_data.keyframe_times.empty())
		{
			sampler.data = CreateEntity();
			scene.animation_datas.Create(sampler.data) = sampler.backwards_compatibility_data;
			sampler.backwards_compatibility_data.keyframe_times.clear();
			sampler.backwards_compatibility_data.keyframe_data.clear();
		}
		if (sampler.data == INVALID_ENTITY || !scene.animation_datas.GetComponent(sampler.data)) { g_iAnimShareMiss[8]++; return false; }
	}

	anim.samplers = src->samplers;
	anim.channels = channels;
	anim.start = src->start;
	anim.end = src->end;
	for (const AnimationComponent::AnimationSampler& sampler : anim.samplers)
		WickedCall_AnimDataAddHolder(sampler.data);

	pAnim = pObject->pAnimationSet->pAnimation;
	pSrcAnim = pSource->pAnimationSet->pAnimation;
	while (pAnim && pSrcAnim)
	{
		for (int i = 0; i < 3; i++)
		{
			pAnim->wickedanimationchannel[i] = pSrcAnim->wickedanimationchannel[i];
			pAnim->wickedanimationsampler[i] = pSrcAnim->wickedanimationsampler[i];
		}
		pAnim = pAnim->pNext;
		pSrcAnim = pSrcAnim->pNext;
	}
	g_iAnimSharedBuilds++;
	return true;
}

// the harness's ANIM_SHARING: clones that shared, key data shared now, the scene's animations and key data, the misses
void WickedCall_AnimSharingInfo(char* pOut, int iSize)
{
	wiScene::Scene& scene = wiScene::GetScene();
	_snprintf(pOut, iSize, "OK: ANIM_SHARING sharedbuilds=%d shareddata=%d animations=%d animdatas=%d missed=%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d providers=%d",
		g_iAnimSharedBuilds, (int)g_AnimDataHolders.size(), (int)scene.animations.GetCount(), (int)scene.animation_datas.GetCount(),
		g_iAnimShareMiss[0], g_iAnimShareMiss[1], g_iAnimShareMiss[2], g_iAnimShareMiss[3], g_iAnimShareMiss[4], g_iAnimShareMiss[5],
		g_iAnimShareMiss[6], g_iAnimShareMiss[7], g_iAnimShareMiss[8], g_iAnimShareMiss[9], g_iAnimShareMiss[10], (int)g_AnimProvider.size());
	pOut[iSize - 1] = 0;
}

// the harness's ANIM_POSE: an object's animation (playing, timer, samplers, its first key data and whether shared) and its
// pose as the sum of its first armature's bones' animated local rotations
void WickedCall_AnimPoseInfo(sObject* pObj, int e, char* pOut, int iSize)
{
	wiScene::Scene& scene = wiScene::GetScene();
	uint64_t animEnt = (pObj && pObj->pAnimationSet) ? pObj->pAnimationSet->wickedanimentityindex : 0;
	const AnimationComponent* anim = animEnt ? scene.animations.GetComponent((Entity)animEnt) : nullptr;
	Entity data0 = (anim && !anim->samplers.empty()) ? anim->samplers[0].data : INVALID_ENTITY;
	float poseSum = 0.0f;
	int bones = 0;
	for (int m = 0; pObj && m < pObj->iMeshCount && bones == 0; m++)
	{
		sMesh* pMesh = pObj->ppMeshList[m];
		if (!pMesh || pMesh->wickedarmatureindex == 0) continue;
		const ArmatureComponent* arm = scene.armatures.GetComponent((Entity)pMesh->wickedarmatureindex);
		if (!arm) continue;
		for (size_t b = 0; b < arm->boneCollection.size() && b < 64; b++)
		{
			const TransformComponent* tr = scene.transforms.GetComponent(arm->boneCollection[b]);
			if (!tr) continue;
			poseSum += fabsf(tr->rotation_local.x) + fabsf(tr->rotation_local.y) * 2.0f + fabsf(tr->rotation_local.z) * 3.0f;
			bones++;
		}
	}
	_snprintf(pOut, iSize, "OK: ANIM_POSE e=%d obj=%d anim=%llu playing=%d timer=%.3f start=%.1f end=%.1f samplers=%d data0=%u shared=%d bones=%d pose=%.5f",
		e, pObj ? (int)pObj->dwObjectNumber : 0, (unsigned long long)animEnt, anim ? (anim->IsPlaying() ? 1 : 0) : -1, anim ? anim->timer : 0.0f,
		anim ? anim->start : 0.0f, anim ? anim->end : 0.0f, anim ? (int)anim->samplers.size() : 0, (unsigned)data0,
		data0 != INVALID_ENTITY && g_AnimDataHolders.find(data0) != g_AnimDataHolders.end() ? 1 : 0, bones, poseSum);
	pOut[iSize - 1] = 0;
}

void WickedCall_RefreshObjectAnimations(sObject* pObject, void* pstateptr)
{
	// get true pointer to loader state
	WickedLoaderState* pstate = (WickedLoaderState*)pstateptr;

	// current scene and root frame
	wiScene::Scene* pScene = &wiScene::GetScene();
	sFrame* pRootFrame = pObject->pFrame;

	// for objects that have animation data, create equivilant for wicked engine
	if (pObject->pAnimationSet)
	{
		// go through [first] animation set[s]
		sAnimationSet* pAnimSet = pObject->pAnimationSet;
		{
			// a refresh (animations appended or replaced since) always builds from the object's own keys
			const bool bRefresh = pAnimSet->wickedanimentityindex > 0;
			if (bRefresh) WickedCall_AnimForgetProvider(pObject);

			// clear any old wicked animation components (in case of a refresh)
			if (pAnimSet->wickedanimentityindex > 0)
			{
				AnimationComponent* animationcomponent = pScene->animations.GetComponent( pAnimSet->wickedanimentityindex );
				if (animationcomponent)
				{
					for (int i = 0; i < animationcomponent->samplers.size(); i++)
					{
						// key data shared with a template or other clones is kept for them
						if (WickedCall_AnimDataRelease(animationcomponent->samplers[i].data))
							wiScene::GetScene().Entity_Remove(animationcomponent->samplers[i].data);
					}
				}
				wiScene::GetScene().Entity_Remove(pAnimSet->wickedanimentityindex);
				pAnimSet->wickedanimentityindex = 0;
			}

			// for each animation, create wicked animation component
			Entity animentity = CreateEntity();
			pScene->names.Create(animentity) = pAnimSet->szName;
			AnimationComponent& animationcomponent = pScene->animations.Create(animentity);
			pAnimSet->wickedanimentityindex = animentity;

			animationcomponent.objectIndex = 0;
			if (pstate->entityMeshMap.size() > 0)
			{
				//PE: TODO better way to indentify supported animation culling objects needed ?
				DWORD objid = pObject->dwObjectNumber;
				int masterId = -1;
				if (t.tupdatee > 0)
				{
					if(t.tupdatee < g.entityelementlist)
						masterId = t.entityelement[t.tupdatee].bankindex;
				}
				if (masterId < 1 && objid > 70000)
				{
					//PE: Locate object.
					for (int i = 0; i < g.entityelementlist; i++)
					{
						if (t.entityelement[i].obj == objid)
						{
							masterId = t.entityelement[i].bankindex;
							break;
						}
					}
				}
				else if (masterId < 1 && objid > 50000 && objid < 60000)
				{
					masterId = objid - 50000;
				}
				if (masterId > 0)
				{
					if (masterId > 0 && masterId < t.entityprofile.size())
					{
						if (t.entityprofile[masterId].ischaracter && (pstate->entityMeshMap.size() >= 4 && pstate->entityMeshMap.size() <= 6))
						{
							//PE: CCP Map all animations to first mesh for culling.
							animationcomponent.objectIndex = pstate->entityMeshMap.begin()->second;
						}
					}
				}
				if (animationcomponent.objectIndex == 0 && objid != 50000)
				{
					//PE: Only 1 mesh for culling will work.
					if (pstate->entityMeshMap.size() == 1)
					{
						animationcomponent.objectIndex = pstate->entityMeshMap.begin()->second;
					}
					else
					{
						//PE: Check for LOD and hidden meshes.
						int iTotalVisible = 0;
						int iVisibleIndex = 0;
						for (unordered_map<int, Entity>::iterator it = pstate->entityMeshMap.begin(); it != pstate->entityMeshMap.end(); ++it)
						{
							ObjectComponent* object = wiScene::GetScene().objects.GetComponent(it->second);
							NameComponent* name = wiScene::GetScene().names.GetComponent(it->second);
							bool bThisLODWillBeHidden = false;
							if(name && pestrcasestr(name->name.c_str(), "LOD_") && !pestrcasestr(name->name.c_str(), "LOD_0"))
								bThisLODWillBeHidden = true;
							if (object)
							{
								if (!bThisLODWillBeHidden && object->IsRenderable())
								{
									iTotalVisible++;
									iVisibleIndex = it->second;
								}
							}
						}
						if (iTotalVisible == 1 && iVisibleIndex > 0)
						{
							animationcomponent.objectIndex = iVisibleIndex;
						}
					}
				}
			}

			// a clone sharing its source's data takes the source's built animation (the keys not converted again)
			if (!bRefresh && WickedCall_ShareSourceAnimations(pObject, pstate, animationcomponent))
				return;

			// increases as add more anim data (all goes into the above animationcomponent)
			int iSamplerAndChannelCount = 0;

			// go through all animations in this set
			sAnimation* pAnim = pAnimSet->pAnimation;
			while (pAnim != NULL)
			{
				//PE: Wicked - Support Matrix animations. convert to pPositionKeys,pRotateKeys,pScaleKeys
				if (pAnim->dwNumMatrixKeys > 0) //&& pAnim->dwNumPositionKeys == 0 && pAnim->dwNumRotateKeys == 0 && pAnim->dwNumScaleKeys == 0)
				{
					// supports appending matrix data to blank or populated pos/rot/scl keys
					DWORD dwNumKeys = pAnim->dwNumMatrixKeys;
					sPositionKey* pPosKeys = new sPositionKey[dwNumKeys];
					sRotateKey* pRotKeys = new sRotateKey[dwNumKeys];
					sScaleKey* pSclKeys = new sScaleKey[dwNumKeys];

					// unpack matrix date.
					for (size_t j = 0; j < dwNumKeys; ++j)
					{
						float fTime = pAnim->pMatrixKeys[j].dwTime;
						GGMATRIX mMat = pAnim->pMatrixKeys[j].matMatrix;
						XMFLOAT4X4 tmatrix;
						tmatrix._11 = mMat._11;	tmatrix._12 = mMat._12;	tmatrix._13 = mMat._13;	tmatrix._14 = mMat._14;
						tmatrix._21 = mMat._21;	tmatrix._22 = mMat._22;	tmatrix._23 = mMat._23;	tmatrix._24 = mMat._24;
						tmatrix._31 = mMat._31;	tmatrix._32 = mMat._32;	tmatrix._33 = mMat._33;	tmatrix._34 = mMat._34;
						tmatrix._41 = mMat._41;	tmatrix._42 = mMat._42;	tmatrix._43 = mMat._43;	tmatrix._44 = mMat._44;
						XMVECTOR S, R, T;
						XMMatrixDecompose(&S, &R, &T, XMLoadFloat4x4(&tmatrix));
						XMFLOAT3 vpos;
						XMStoreFloat3(&vpos, T);
						XMFLOAT4 vrot;
						XMStoreFloat4(&vrot, R);
						XMFLOAT3 vscale;
						XMStoreFloat3(&vscale, S);
						pPosKeys[j].dwTime = fTime;
						pRotKeys[j].dwTime = fTime;
						pSclKeys[j].dwTime = fTime;
						pPosKeys[j].vecPos.x = vpos.x;
						pPosKeys[j].vecPos.y = vpos.y;
						pPosKeys[j].vecPos.z = vpos.z;
						pRotKeys[j].Quaternion.x = vrot.x;
						pRotKeys[j].Quaternion.y = vrot.y;
						pRotKeys[j].Quaternion.z = vrot.z;
						pRotKeys[j].Quaternion.w = vrot.w;
						pSclKeys[j].vecScale.x = vscale.x;
						pSclKeys[j].vecScale.y = vscale.y;
						pSclKeys[j].vecScale.z = vscale.z;
					}

					// remove matrix keys
					SAFE_DELETE(pAnim->pMatrixKeys);
					pAnim->dwNumMatrixKeys = 0;

					// set the anim ptrs
					sPositionKey* pNewPosKeys = new sPositionKey[pAnim->dwNumPositionKeys+dwNumKeys];
					sRotateKey* pNewRotKeys = new sRotateKey[pAnim->dwNumRotateKeys+dwNumKeys];
					sScaleKey* pNewSclKeys = new sScaleKey[pAnim->dwNumScaleKeys+dwNumKeys];

					// append new keys to whole
					if ( pAnim->dwNumPositionKeys > 0 ) memcpy (pNewPosKeys, pAnim->pPositionKeys, sizeof(sPositionKey)*pAnim->dwNumPositionKeys);
					memcpy ((char*)pNewPosKeys+(sizeof(sPositionKey)*pAnim->dwNumPositionKeys), pPosKeys, sizeof(sPositionKey)*dwNumKeys);
					if ( pAnim->dwNumRotateKeys > 0 ) memcpy (pNewRotKeys, pAnim->pRotateKeys, sizeof(sRotateKey)*pAnim->dwNumRotateKeys);
					memcpy ((char*)pNewRotKeys+(sizeof(sRotateKey)*pAnim->dwNumRotateKeys), pRotKeys, sizeof(sRotateKey)*dwNumKeys);
					if ( pAnim->dwNumScaleKeys > 0 ) memcpy (pNewSclKeys, pAnim->pScaleKeys, sizeof(sScaleKey)*pAnim->dwNumScaleKeys);
					memcpy ((char*)pNewSclKeys+(sizeof(sScaleKey)*pAnim->dwNumScaleKeys), pSclKeys, sizeof(sScaleKey)*dwNumKeys);

					// set the new anim ptrs
					SAFE_DELETE(pAnim->pPositionKeys);
					SAFE_DELETE(pAnim->pRotateKeys);
					SAFE_DELETE(pAnim->pScaleKeys);
					pAnim->pPositionKeys = pNewPosKeys;
					pAnim->pRotateKeys = pNewRotKeys;
					pAnim->pScaleKeys = pNewSclKeys;
					pAnim->dwNumPositionKeys += dwNumKeys;
					pAnim->dwNumRotateKeys += dwNumKeys;
					pAnim->dwNumScaleKeys += dwNumKeys;

					// free resources
					SAFE_DELETE(pPosKeys);
					SAFE_DELETE(pRotKeys);
					SAFE_DELETE(pSclKeys);
				}

				// new anim means new frame with anim data to consider)
				int iOffset = iSamplerAndChannelCount;

				// work out how many samplers/channels are needed

				//PE: OPTIMIZING No need to process scale keys if not used. (RunAnimationUpdateSystem is slow). most anim dont use scale.
				bool bGotScale = false;
				if (pAnim->dwNumScaleKeys > 0)
				{
					for (size_t j = 0; j < pAnim->dwNumScaleKeys; ++j)
					{
						XMFLOAT3 vec3;
						vec3.x = pAnim->pScaleKeys[j].vecScale.x;
						vec3.y = pAnim->pScaleKeys[j].vecScale.y;
						vec3.z = pAnim->pScaleKeys[j].vecScale.z;
						if (vec3.x != 1.0f || vec3.y != 1.0f || vec3.z != 1.0f)
						{
							bGotScale = true;
							break;
						}
					}
				}

				bool bSamplerChannelsMask[3];
				bSamplerChannelsMask[0] = false;
				bSamplerChannelsMask[1] = false;
				bSamplerChannelsMask[2] = false;
				int iSamplerChannelsNeeded = 0;
				if (pAnim->dwNumPositionKeys > 0) { iSamplerChannelsNeeded++; bSamplerChannelsMask[0] = true; }
				if (pAnim->dwNumRotateKeys > 0) { iSamplerChannelsNeeded++; bSamplerChannelsMask[1] = true; }
				if (bGotScale && pAnim->dwNumScaleKeys > 0) { iSamplerChannelsNeeded++; bSamplerChannelsMask[2] = true; }
				iSamplerAndChannelCount += iSamplerChannelsNeeded;

				// calculate size of samplers (to hold raw data)
				animationcomponent.samplers.resize(iSamplerAndChannelCount);
				int iSamplerOffset = iOffset;
				for (int i = 0; i < 3; i++)
				{
					if (bSamplerChannelsMask[i] == true)
					{
						animationcomponent.samplers[iSamplerOffset].mode = AnimationComponent::AnimationSampler::Mode::LINEAR;
						int count = 0;
						if (i == 0) count = pAnim->dwNumPositionKeys;
						if (i == 1) count = pAnim->dwNumRotateKeys;
						if (i == 2) count = pAnim->dwNumScaleKeys;
						animationcomponent.samplers[iSamplerOffset].backwards_compatibility_data.keyframe_times.resize(count);
						for (size_t j = 0; j < count; ++j)
						{
							float time = 0.0f;
							if (i == 0) time = (float)pAnim->pPositionKeys[j].dwTime;
							if (i == 1) time = (float)pAnim->pRotateKeys[j].dwTime;
							if (i == 2) time = (float)pAnim->pScaleKeys[j].dwTime;
							animationcomponent.samplers[iSamplerOffset].backwards_compatibility_data.keyframe_times[j] = time;
							animationcomponent.start = min(animationcomponent.start, time);
							animationcomponent.end = max(animationcomponent.end, time);
						}
						if (i == 1)
						{
							// rotation
							animationcomponent.samplers[iSamplerOffset].backwards_compatibility_data.keyframe_data.resize(count * 4);
							for (size_t j = 0; j < count; ++j)
							{
								XMFLOAT4 rot;
								rot.x = pAnim->pRotateKeys[j].Quaternion.x;
								rot.y = pAnim->pRotateKeys[j].Quaternion.y;
								rot.z = pAnim->pRotateKeys[j].Quaternion.z;
								rot.w = pAnim->pRotateKeys[j].Quaternion.w;
								((XMFLOAT4*)animationcomponent.samplers[iSamplerOffset].backwards_compatibility_data.keyframe_data.data())[j] = rot;
							}
						}
						else
						{
							// position or scale
							animationcomponent.samplers[iSamplerOffset].backwards_compatibility_data.keyframe_data.resize(count * 3);
							for (size_t j = 0; j < count; ++j)
							{
								XMFLOAT3 vec3;
								if (i == 0)
								{
									vec3.x = pAnim->pPositionKeys[j].vecPos.x;
									vec3.y = pAnim->pPositionKeys[j].vecPos.y;
									vec3.z = pAnim->pPositionKeys[j].vecPos.z;
								}
								else
								{
									vec3.x = pAnim->pScaleKeys[j].vecScale.x;
									vec3.y = pAnim->pScaleKeys[j].vecScale.y;
									vec3.z = pAnim->pScaleKeys[j].vecScale.z;
								}
								((XMFLOAT3*)animationcomponent.samplers[iSamplerOffset].backwards_compatibility_data.keyframe_data.data())[j] = vec3;
							}
						}
						iSamplerOffset++;
					}
				}

				// calculate size of channels (to direct anim data to target)
				animationcomponent.channels.resize(iSamplerAndChannelCount);
				int iChannelOffset = iOffset;
				for (size_t i = 0; i < 3; ++i)
				{
					if (bSamplerChannelsMask[i] == true)
					{
						//PE: All channels MUST have a target , or wicked will crash.
						//PE: Target is used to get the transform
						sFrame*	pFrameMustSet = pAnim->pFrame;
						if (!pFrameMustSet)
						{
							// if pframe not found assume animation is for pRootFrame
							pFrameMustSet = pRootFrame;
						}
						if (pFrameMustSet)
						{
							// set the target, samplerindex and type for this channel item
							int iFrameIndexForThisAnim = pFrameMustSet->iID;
							wiECS::Entity thisTarget = wiECS::INVALID_ENTITY;
							if (pstate) thisTarget = pstate->entityMap[iFrameIndexForThisAnim];
							animationcomponent.channels[iChannelOffset].target = thisTarget;
							animationcomponent.channels[iChannelOffset].samplerIndex = (uint32_t)iChannelOffset;
							if (i == 0) animationcomponent.channels[iChannelOffset].path = AnimationComponent::AnimationChannel::Path::TRANSLATION;
							if (i == 1) animationcomponent.channels[iChannelOffset].path = AnimationComponent::AnimationChannel::Path::ROTATION;
							if (i == 2) animationcomponent.channels[iChannelOffset].path = AnimationComponent::AnimationChannel::Path::SCALE;

							// new features of the wicked animation system
							animationcomponent.channels[iChannelOffset].iUsePreFrame = 0;
							animationcomponent.channels[iChannelOffset].vPreFrameScale = XMVectorSet(1, 1, 1, 0);
							animationcomponent.channels[iChannelOffset].qPreFrameRotation = XMQuaternionRotationRollPitchYaw(0, 0, 0);
							animationcomponent.channels[iChannelOffset].vPreFrameTranslation = XMVectorSet(0, 0, 0, 0);
							int iThisSamplerOffset = animationcomponent.channels[iChannelOffset].samplerIndex;

							// finally store channel and sampler offsets for this animation item
							pAnim->wickedanimationchannel[i] = iChannelOffset;
							pAnim->wickedanimationsampler[i] = iThisSamplerOffset;

							// next channel
							iChannelOffset++;
						}
					}
				}

				// next animation
				pAnim = pAnim->pNext;
			}

			// built from its own keys: a clone keyed by what replaced its animations provides them to the next such clone
			if (!bRefresh) WickedCall_AnimMaybeProvide(pObject);
		}
	}
}

void WickedCall_AddObject ( sObject* pObject )
{
	WickedCallProbeScopeAnyThread probe(WICKEDCALL_PROBE_OBJECT_ADD);

	// delibeately not create the wicked object, speeds up everything in wicked engine
	// until the object actually needed (only used for decals/explosions/particles which require 1000's of objects)
	if (g_bWickedCreateOnlyWhenUsed == true)
	{
		// soon to be replaced with nicer GPU particles
		pObject->wickedrootentityindex = 0;
		return;
	}

	if (pObject->iMeshCount >= 590)
	{
		//PE: Get stack overflow when object have more then 600 meshes.
		// Walled Garden Pack\Mausoleum 05.fpe
		return;
	}

	// ensure wickedloaderstateptr deleted first
	if (pObject->wickedloaderstateptr)
	{
		delete pObject->wickedloaderstateptr;
		pObject->wickedloaderstateptr = NULL;
	}

	// reject if no mesh
	if (pObject->ppMeshList == NULL)
		return;

	// for structures, allow to pass if object has at least one mesh with geometry in it
	bool bhasGeometry = false;
	for (int m = 0; m < pObject->iMeshCount; m++) if (pObject->ppMeshList[m]->dwVertexCount > 0) bhasGeometry = true;
	if (bhasGeometry == false) return;

	// instead of creating a scene and merging, just add direct to main scene (faster?)
	wiScene::Scene* pScene = &wiScene::GetScene();

	// create scene object (will contain created object we are adding)
	Entity rootEntity = CreateEntity();
	pScene->transforms.Create(rootEntity);

	// create materials, but do not load textures, done later when load textures
	for ( int iM = 0; iM < pObject->iMeshCount; iM++ )
	{
		sMesh* pMesh = pObject->ppMeshList[iM];
		if (pMesh)
		{
			if (pMesh->pTextures)
			{
				char* pTextureFilename = pMesh->pTextures[0].pName;
				if ( pTextureFilename )
				{
					// create material, texture them later on
					if (!(pMesh->bInstanced && pMesh->master_wickedmeshindex > 0))
					{
						//PE: No need to create material for Instanced objects.
						wiECS::Entity materialEntity = pScene->Entity_CreateMaterial(pTextureFilename);
						wiScene::MaterialComponent& material = *pScene->materials.GetComponent(materialEntity);
						material.baseColor = XMFLOAT4(1, 1, 1, 1);
						pMesh->wickedmaterialindex = materialEntity;

						// LB: ensure transparency is respected in wicked
						if (pMesh->bTransparency == true)
							material.userBlendMode = BLENDMODE_ALPHA;
						else
							material.userBlendMode = BLENDMODE_OPAQUE;

						// LB: assume that transparent meshes cast no shadows
						if (pMesh->bTransparency == true)
							material.SetCastShadow(false);
						else
							material.SetCastShadow(true);
					}
					else
					{
						pMesh->wickedmaterialindex = 0; //PE: We use master material index.
					}
				}
			}
		}
	}
	if (pScene->materials.GetCount() == 0)
	{
		// if no material created above, add default material for mesh
		wiECS::Entity materialEntity = pScene->Entity_CreateMaterial("defaultMaterial");
		wiScene::MaterialComponent& material = *pScene->materials.GetComponent(materialEntity);
		material.baseColor = XMFLOAT4(1, 1, 1, 1);

		// apply default material to all meshes in this object
		for (int iM = 0; iM < pObject->iMeshCount; iM++)
			if (pObject->ppMeshList[iM])
				pObject->ppMeshList[iM]->wickedmaterialindex = materialEntity;
	}
	SpawnProbe_Sub("wicked: materials");

	// if object has bones (animation), then need an armature - done inside LoadNode
	// but need to reset wickedarmatureindex IDs as this scene is a temporarly one, to be merged at the end
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
		if (pObject->ppMeshList[iM]->dwBoneCount > 0)
			pObject->ppMeshList[iM]->wickedarmatureindex = 0;

	// Create transform hierarchy, assign objects, meshes, armatures, cameras
	WickedLoaderState state;
	state.scene = pScene;
	state.storeMasterRootEntityIndex = rootEntity;
	sFrame* pRootFrame = pObject->pFrame;
	WickedCall_LoadNode ( pRootFrame, rootEntity, rootEntity, state );
	SpawnProbe_Sub("wicked: nodes and meshes");
	

	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		sMesh* pDBOMesh = pObject->ppMeshList[iM];
		if (pDBOMesh)
		{
			uint64_t meshindex = pDBOMesh->wickedmeshindex;
			if (meshindex > 0)
			{
				wiScene::MeshComponent* mesh = pScene->meshes.GetComponent(meshindex);
				if (mesh)
				{
					if (mesh->vertex_colors.size() > 0)
					{
						uint64_t wickedmaterialindex = pDBOMesh->wickedmaterialindex;
						if(wickedmaterialindex == 0)
							wickedmaterialindex = pDBOMesh->master_wickedmaterialindex;
						if (wickedmaterialindex != 0)
						{
							wiScene::MaterialComponent* material = pScene->materials.GetComponent(wickedmaterialindex);
							if (material)
							{
								//PE: defaults.
								material->roughness = 1;
								material->metalness = 0;
								material->reflectance = 0.04f;// 0.002f;
								if (pDBOMesh->iReservedForFuture > 10)
								{
									//PE: activate as lod object. with vertexcolors off by default.
									if (pDBOMesh->pFrameAttachedTo)
									{
										ObjectComponent* object = wiScene::GetScene().objects.GetComponent(pDBOMesh->pFrameAttachedTo->wickedobjindex);
										if (object)
										{
											//pDBOMesh->pFrameAttachedTo->wickedobjindex
											object->SetLOD(true);
											object->SetLodDistance(pDBOMesh->iReservedForFuture);
										}
									}
								}
								else
									material->SetUseVertexColors(true);
								material->SetDirty();
							}
						}
					}
				}
			}
		}
	}

	SpawnProbe_Sub("wicked: mesh settings");

	// Create armature-bone mappings (connect armature bone collection to frame entities created in LoadNode)
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		sMesh* pDBOMesh = pObject->ppMeshList[iM];
		if (pDBOMesh->dwBoneCount > 0)
		{
			if (pDBOMesh->wickedarmatureindex != 0)
			{
				ArmatureComponent& armature = *pScene->armatures.GetComponent(pDBOMesh->wickedarmatureindex);
				armature.boneCollection.resize(pDBOMesh->dwBoneCount);
				for (size_t i = 0; i < pDBOMesh->dwBoneCount; ++i)
				{
					// for each bone within this mesh, find the frame that matches the name
					sFrame* pFoundFrame = NULL;
					LPSTR pSearchFor = pDBOMesh->pBones[i].szName;
					for (int iFindFrame = 0; iFindFrame < pObject->iFrameCount; iFindFrame++)
					{
						if (stricmp(pObject->ppFrameList[iFindFrame]->szName, pSearchFor) == NULL)
						{
							// found frame that matches this bone name
							pFoundFrame = pObject->ppFrameList[iFindFrame];
							break;
						}
					}
					if (pFoundFrame)
					{
						// get the bone entity from the hierarchy
						Entity boneEntity = state.entityMap[pFoundFrame->iID];

						// assign the bone entity to this armature mesh's bone collection
						armature.boneCollection[i] = boneEntity;
					}
				}

				//PE: Make sure all boneCollection has a transform , or we get a crash.
				for (Entity boneEntity : armature.boneCollection)
				{
					const TransformComponent& bone = *pScene->transforms.GetComponent(boneEntity);
					if (!&bone)
					{
						pScene->armatures.Remove(pDBOMesh->wickedarmatureindex);
						pDBOMesh->wickedarmatureindex = 0;
						break;
					}
				}
			}
		}
	}
	SpawnProbe_Sub("wicked: armatures");

	// Create animations (from animation data stored in DBO)
	WickedLoaderState* pCopyLoaderState = new WickedLoaderState;
	pCopyLoaderState->scene = state.scene;
	pCopyLoaderState->storeMasterRootEntityIndex = state.storeMasterRootEntityIndex;
	pCopyLoaderState->entityMap = state.entityMap;
	pCopyLoaderState->entityMeshMap = state.entityMeshMap;

	//int objectindex = state.entityMap[pObject->pFrame->iID];
	WickedCall_RefreshObjectAnimations(pObject, (void*)pCopyLoaderState);
	SpawnProbe_Sub("wicked: animations");

	// trigger an update to the root entity transform
	wiScene::TransformComponent* pATransform = pScene->transforms.GetComponent(rootEntity);
	pATransform->SetDirty(true);

	// set a transform for the object
	wiScene::TransformComponent* pRootTransform = pScene->transforms.GetComponent(rootEntity);
	pRootTransform->Translate(XMFLOAT3(0, 0, 0));
	pRootTransform->UpdateTransform();

	// stores wicked's object entity 'ID' so object can reference by sObject ptr
	pObject->wickedrootentityindex = rootEntity;
	pObject->wickedloaderstateptr = (void*)pCopyLoaderState;
}

void WickedCall_SetObjectSpeed(sObject* pObject, float fSpeed)
{
	// set the newly added speed modifier in wicked
	if ( pObject->pAnimationSet )
	{
		sAnimationSet* pAnimSet = pObject->pAnimationSet;
		{
			Entity animentity = pAnimSet->wickedanimentityindex;
			AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(animentity);
			if (animationcomponent)
			{
				// not all animation entries have data (FBX imports can have empty animation sets!)
				animationcomponent->SetSpeed(fSpeed*50); //PE: (ORG:50) Need to adjust this to fit old speed.
			}
		}
	}
}

//PE: this works for doors and other animation controlls by lua.
//PE: but dont work for guns , as they rely on the playing status.
//PE: so we cant do this at the moment.
//PE: Perhaps its better to control this directly in the lua scripts ?
void WickedCall_CheckAnimationDone(sObject* pObject)
{
	// set the newly added speed modifier in wicked
	if (pObject->pAnimationSet)
	{
		float fEndFrame = -1;
		sAnimationSet* pAnimSet = pObject->pAnimationSet;
		{
			Entity animentity = pAnimSet->wickedanimentityindex;
			AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(animentity);
			if(animationcomponent)
			{
				//PE: Wicked dont stop animations by itself, WickedCall_SetObjectSpeed is called all the time.
				//PE: So check here if we need to stop the animation.
				if (animationcomponent->IsPlaying())
				{
					//PE: pObject->bAnimPlaying is not set anywhere.
					pObject->bAnimPlaying = true;
					//float timer = animationcomponent->timer;
					//float length = animationcomponent->GetLength();
					bool isended = animationcomponent->IsEnded();
					bool islooped = animationcomponent->IsLooped();
					if (isended && !islooped)
					{
						fEndFrame = animationcomponent->end;
						animationcomponent->SetLooped(false);
						animationcomponent->Stop();
						pObject->bAnimPlaying = false;
						//PE: Must make sure we are set at the last frame.
						//PE: Fix - https://thegamecreators.teamwork.com/index.cfm#/tasks/21003817?c=10406263 ,
						animationcomponent->timer = fEndFrame;
						animationcomponent->SetUpdateOnce();
					}
				}
			}
		}
	}
}

bool WickedCall_GetAnimationPlayingState (sObject* pObject)
{
	sAnimationSet* pAnimSet = pObject->pAnimationSet;
	if (pAnimSet)
	{
		Entity animentity = pAnimSet->wickedanimentityindex;
		AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(animentity);
		if(animationcomponent)
			if (animationcomponent->IsPlaying())
				return true;
	}
	return false;
}

void WickedCall_SetAnimationLerpFactor (sObject* pObject)
{
	sAnimationSet* pAnimSet = pObject->pAnimationSet;
	if (pAnimSet)
	{
		Entity animentity = pAnimSet->wickedanimentityindex;
		AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(animentity);
		if (animationcomponent)
		{
			if (animationcomponent->updateonce == false)
			{
				animationcomponent->amount = pObject->fAnimInterp;
			}
		}
	}
}

void WickedCall_PlayObject(sObject* pObject, float fStart, float fEnd, bool bLooped)
{
	if ( pObject->pAnimationSet )
	{
		sAnimationSet* pAnimSet = pObject->pAnimationSet;
		if (!pAnimSet)
			return;
		{
			Entity animentity = pAnimSet->wickedanimentityindex;
			AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(animentity);
			if (animationcomponent)
			{
				animationcomponent->start = fStart;
				if (fEnd != -1)
				{
					animationcomponent->end = fEnd;
				}
				animationcomponent->timer = fStart;
				if (animationcomponent->updateonce == false)
				{
					animationcomponent->amount = pObject->fAnimInterp;
				}
				animationcomponent->SetLooped(bLooped);
				animationcomponent->Play();
			}
		}
	}
}

void WickedCall_InstantObjectFrameUpdate(sObject* pObject)
{
	if (pObject->pAnimationSet)
	{
		sAnimationSet* pAnimSet = pObject->pAnimationSet;
		Entity animentity = pAnimSet->wickedanimentityindex;
		AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(animentity);
		if (animationcomponent)
		{
			animationcomponent->updateonce = true;
			animationcomponent->amount = 1;
		}
	}
}

void WickedCall_GetObjectAnimationData(sObject* pObject, float* pStart, float* pFinish )
{
	if ( pObject->pAnimationSet )
	{
		sAnimationSet* pAnimSet = pObject->pAnimationSet;
		Entity animentity = pAnimSet->wickedanimentityindex;
		AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(animentity);
		if (animationcomponent)
		{
			*pStart = animationcomponent->start;
			*pFinish = animationcomponent->end;
		}
	}
}

void WickedCall_StopObject(sObject* pObject)
{
	if (pObject)
	{
		sAnimationSet* pAnimSet = pObject->pAnimationSet;
		if (pAnimSet)
		{
			Entity animentity = pAnimSet->wickedanimentityindex;
			AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(animentity);
			if (animationcomponent )
				animationcomponent->Stop();
		}
	}
}

void WickedCall_SetObjectFrame(sObject* pObject, float fFrame)
{
	if ( pObject->pAnimationSet )
	{
		sAnimationSet* pAnimSet = pObject->pAnimationSet;
		{
			Entity animentity = pAnimSet->wickedanimentityindex;
			AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(animentity);
			if (animationcomponent)
			{
				animationcomponent->SetLooped(false);
				animationcomponent->Stop();
				animationcomponent->timer = fFrame;
				animationcomponent->SetUpdateOnce();
			}
		}
	}
}

void WickedCall_SetObjectFrameEx(sObject* pObject, float fFrame)
{
	// used when want to set the framr even if looping or playing
	if (pObject->pAnimationSet)
	{
		sAnimationSet* pAnimSet = pObject->pAnimationSet;
		{
			Entity animentity = pAnimSet->wickedanimentityindex;
			AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(animentity);
			if (animationcomponent)
			{
				animationcomponent->timer = fFrame;
				animationcomponent->SetUpdateOnce();
			}
		}
	}
}

float WickedCall_GetObjectFrame(sObject* pObject)
{
	float fFrame = 0.0f;
	if (pObject)
	{
		if (pObject->pAnimationSet)
		{
			// first animset only for frame return
			sAnimationSet* pAnimSet = pObject->pAnimationSet;
			Entity animentity = pAnimSet->wickedanimentityindex;
			AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(animentity);
			if (animationcomponent)
			{
				fFrame = animationcomponent->timer;
			}
		}
	}
	return fFrame;
}

float WickedCall_GetObjectRealFrame(sObject* pObject)
{
	// special 
	float fFrame = 0.0f;
	if (pObject->pAnimationSet)
	{
		// first animset only for frame return
		sAnimationSet* pAnimSet = pObject->pAnimationSet;
		Entity animentity = pAnimSet->wickedanimentityindex;
		AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(animentity);
		if (animationcomponent)
		{
			fFrame = animationcomponent->timer;
			if (animationcomponent->IsLooped())
			{
				// special situation where looped animations have an extra 1.0f after the loop end to interp back to first frame
				// and this frame returned represents the real frame in the anim data, not the animation.timer frame which tracks the raw position in the seqwence (timer)
				if (fFrame >= animationcomponent->end)
				{
					// the assumption is that the _timers are all aligned as 1.0f timings so they match key frame subscripts
					float fInterpT = fFrame - animationcomponent->end;
					fFrame = animationcomponent->start + fInterpT;
				}
			}
		}
	}
	return fFrame;
}

bool WickedCall_GetObjectPlaying(sObject* pObject)
{
	if (pObject)
	{
		if (pObject->pAnimationSet)
		{
			sAnimationSet* pAnimSet = pObject->pAnimationSet;
			Entity animentity = pAnimSet->wickedanimentityindex;
			AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(animentity);
			if (animationcomponent->IsPlaying())
			{
				return true;
			}
		}
	}
	return false;
}

bool bBlockSceneUpdate = false;
void WickedCall_RemoveObject( sObject* pObject )
{
	// its animation goes with it, so it no longer provides one to share
	WickedCall_AnimForgetProvider(pObject);

	// when removing assets from the wicked engine scene
	uint64_t rootEntity = pObject->wickedrootentityindex;
	if (rootEntity > 0)
	{
		WickedCall_SetObjectVisible(pObject, false);
		wiJobSystem::context ctx;
		wiJobSystem::Wait(ctx);

		// stop any animation playing
		WickedCall_StopObject(pObject);

		// remove any animcomponents
		if (pObject->pAnimationSet)
		{
			sAnimationSet* pAnimSet = pObject->pAnimationSet;
			{
				if (pAnimSet->wickedanimentityindex > 0)
				{				
					AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent( pAnimSet->wickedanimentityindex );
					if (animationcomponent)
					{
						for (int i = 0; i < animationcomponent->samplers.size(); i++)
						{
							// key data shared with a template or other clones is kept for them
							if (WickedCall_AnimDataRelease(animationcomponent->samplers[i].data))
								wiScene::GetScene().Entity_Remove(animationcomponent->samplers[i].data);
						}
					}
					wiScene::GetScene().Entity_Remove(pAnimSet->wickedanimentityindex);
					pAnimSet->wickedanimentityindex = 0;
				}
			}
		}

		// remove all entities associated with all frames of this object, before their meshes, so no object of the scene
		// is left using a removed mesh (g_bWickedKeepMeshesInUse keeps one that is)
		for (int iF = 0; iF < pObject->iFrameCount; iF++)
		{
			sFrame* pFrame = pObject->ppFrameList[iF];
			if (pFrame)
			{
				wiScene::GetScene().Entity_Remove(pFrame->wickedobjindex);
				pFrame->wickedobjindex = 0;
			}
		}

		// remove all materials and armature used by any mesh
		for (int iM = 0; iM < pObject->iMeshCount; iM++)
		{
			sMesh* pMesh = pObject->ppMeshList[iM];
			if (pMesh)
			{		
				if (pMesh->wickedmeshindex > 0)
				{
					if(!pMesh->bInstanced)
						wiScene::GetScene().Entity_Remove(pMesh->wickedmeshindex);
					pMesh->wickedmeshindex = 0;
				}
				if (pMesh->wickedmaterialindex > 0)
				{				
					if (!pMesh->bInstanced)
						wiScene::GetScene().Entity_Remove(pMesh->wickedmaterialindex);
					pMesh->wickedmaterialindex = 0;
				}
				if (pMesh->wickedarmatureindex > 0)
				{
					if (!pMesh->bInstanced)
						wiScene::GetScene().Entity_Remove(pMesh->wickedarmatureindex);
					pMesh->wickedarmatureindex = 0;
				}
			}
		}

		// look at editor on how objects are thoroughly deleted
		wiScene::GetScene().Entity_Remove(rootEntity);
		pObject->wickedrootentityindex = 0;

		// ensure wickedloaderstateptr deleted first
		if (pObject->wickedloaderstateptr)
		{
			delete pObject->wickedloaderstateptr;
			pObject->wickedloaderstateptr = NULL;
		}

		// finally update scene with removals
		if(!bBlockSceneUpdate)
			wiScene::GetScene().Update(0);
	}
}

void WickedCall_SetTexturePath(LPSTR pPath)
{
	g_pWickedTexturePath = pPath;
}

// GG: TextureMesh asks the same file questions for every clone of a model, about 11 a mesh at ~0.035 ms each through
// the writable-folder and workshop redirects (a Supply_Crate's 35 meshes: 385 checks, 14 ms a spawn, run 292). While a
// game runs, when texture files don't come and go, each answer is kept: forgotten when a game starts or ends, and when
// a surface map is made here
static std::unordered_map<std::string, int> g_TextureFileExists[2];
static int g_iTextureFileExistsMode = -1;

void WickedCall_ForgetTextureFiles(void)
{
	g_TextureFileExists[0].clear();
	g_TextureFileExists[1].clear();
}

static int WickedCall_TextureFileExistKept(LPSTR pFilename, int iPrefDDS)
{
	extern int tgamesetismapeditormode;
	if (g_iTextureFileExistsMode != tgamesetismapeditormode)
	{
		WickedCall_ForgetTextureFiles();
		g_iTextureFileExistsMode = tgamesetismapeditormode;
	}
	if (tgamesetismapeditormode != 0 || pFilename == NULL) return iPrefDDS ? FileExistPrefDDS(pFilename) : FileExist(pFilename);
	std::unordered_map<std::string, int>& kept = g_TextureFileExists[iPrefDDS ? 1 : 0];
	auto it = kept.find(pFilename);
	if (it != kept.end()) return it->second;
	int iExists = iPrefDDS ? FileExistPrefDDS(pFilename) : FileExist(pFilename);
	kept[pFilename] = iExists;
	return iExists;
}

static int WickedCall_TextureFileExist(LPSTR pFilename) { return WickedCall_TextureFileExistKept(pFilename, 0); }
static int WickedCall_TextureFileExistPrefDDS(LPSTR pFilename) { return WickedCall_TextureFileExistKept(pFilename, 1); }

void WickedCall_TextureMesh(sMesh* pMesh)
{
	if (pMesh)
	{
		if (g_bWickedUseImagePtrInsteadOfTexFile == true)
		{
			// uses special way to texture a wicked object, using the old DX11 texture image ptr
			WickedCall_TextureMeshWithImagePtr(pMesh,g_iWickedPutInEmissiveMode);
		}
		else
		{
			// get wicked meshID
			wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
			if (mesh)
			{
				// special flag which will wipe out texture info
				if (g_bWickedIgnoreTextureInfo == true)
				{
					// used when we do NOT want textures from loaded objects, we have a wicked new approach for that object :)
					for( int i = 0; i < pMesh->dwTextureCount; i++ ) strcpy(pMesh->pTextures[i].pName, "");
				}

				// get mesh texture filename
				char* pTextureFilename = pMesh->pTextures[0].pName;

				//PE: check if we can find a multimaterial textures.
				if (pTextureFilename && strlen(pTextureFilename) < 1)
				{
					if (pMesh && pMesh->bUseMultiMaterial)
					{
						if (pMesh->pMultiMaterial && pMesh->pMultiMaterial[0].pName)
						{
							pTextureFilename = pMesh->pMultiMaterial[0].pName;
						}
					}
				}
				std::string sTextureFilenameBase = pTextureFilename;

				// get material from mesh
				uint64_t materialEntity = mesh->subsets[0].materialID;
				wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);

				// set DEFAULT RAW material values
				pObjectMaterial->baseColor = XMFLOAT4(1, 1, 1, 1);

				// if surface texture specified, but ROUGH,METAL,AO empty, fill them as no reference to preserve at this point
				if (pMesh->dwTextureCount >= GG_MESH_TEXTURE_SURFACE && strlen(pMesh->pTextures[GG_MESH_TEXTURE_SURFACE].pName) != 0)
				{
					if (strlen(pMesh->pTextures[GG_MESH_TEXTURE_ROUGHNESS].pName) == 0)
					{
						strcpy (pMesh->pTextures[GG_MESH_TEXTURE_ROUGHNESS].pName, pMesh->pTextures[GG_MESH_TEXTURE_SURFACE].pName);
						pMesh->pTextures[GG_MESH_TEXTURE_ROUGHNESS].channelMask = (15)+(1 << 4);
					}
					if (strlen(pMesh->pTextures[GG_MESH_TEXTURE_METALNESS].pName) == 0)
					{
						strcpy (pMesh->pTextures[GG_MESH_TEXTURE_METALNESS].pName, pMesh->pTextures[GG_MESH_TEXTURE_SURFACE].pName);
						pMesh->pTextures[GG_MESH_TEXTURE_METALNESS].channelMask = (15)+(2 << 4);
					}
					if (strlen(pMesh->pTextures[GG_MESH_TEXTURE_OCCLUSION].pName) == 0)
					{
						strcpy (pMesh->pTextures[GG_MESH_TEXTURE_OCCLUSION].pName, pMesh->pTextures[GG_MESH_TEXTURE_SURFACE].pName);
						pMesh->pTextures[GG_MESH_TEXTURE_OCCLUSION].channelMask = (15)+(0 << 4);
					}
				}

				// set roughness strength if have texture
				pObjectMaterial->roughness = 0.0f;
				if ( pMesh->dwTextureCount > GG_MESH_TEXTURE_ROUGHNESS && strlen(pMesh->pTextures[GG_MESH_TEXTURE_ROUGHNESS].pName)!=0 )
					pObjectMaterial->roughness = 1.0f;

				// set metalness strength if have texture
				pObjectMaterial->metalness = 0.0f;
				if ( pMesh->dwTextureCount > GG_MESH_TEXTURE_METALNESS && strlen(pMesh->pTextures[GG_MESH_TEXTURE_METALNESS].pName)!=0 )
					pObjectMaterial->metalness = 1.0f;

				// set roughness strength if have texture
				pObjectMaterial->emissiveColor.w = 0.0f;
				if (pMesh->dwTextureCount > GG_MESH_TEXTURE_EMISSIVE && strlen(pMesh->pTextures[GG_MESH_TEXTURE_EMISSIVE].pName) != 0)
					pObjectMaterial->emissiveColor.w = 0.0f; // 64.0f; corrected default as it was before, no emissive strength until set
				
				// default reflectance
				pObjectMaterial->reflectance = 0.04f;// 0.002f;

				//Make sure Trees And Veg get alpharef.
				float fAlphaRef = WickedGetTreeAlphaRef();
				pObjectMaterial->alphaRef = fAlphaRef;

				// split passed in texture path/name
				std::string sFoundTexturePath = "";
				std::string sFoundTextureFilename = sTextureFilenameBase;
				std::string sFoundTextureType = "";
				char pSplitTextureFilenameBase[MAX_PATH];
				strcpy(pSplitTextureFilenameBase, sTextureFilenameBase.c_str());
				for (int n = strlen(pSplitTextureFilenameBase); n > 0; n--)
				{
					if (pSplitTextureFilenameBase[n] == '\\' || pSplitTextureFilenameBase[n] == '/')
					{
						sFoundTextureFilename = pSplitTextureFilenameBase + n + 1;
						pSplitTextureFilenameBase[n + 1] = 0;
						sFoundTexturePath = pSplitTextureFilenameBase;
						break;
					}
				}
				strcpy(pSplitTextureFilenameBase, sFoundTextureFilename.c_str());
				for (int n = strlen(pSplitTextureFilenameBase); n > 0; n--)
				{
					if (pSplitTextureFilenameBase[n] == '.')
					{
						sFoundTextureType = pSplitTextureFilenameBase + n;
						pSplitTextureFilenameBase[n] = 0;
						sFoundTextureFilename = pSplitTextureFilenameBase;
						break;
					}
				}

				// will be using "FileExistPrefDDS" as file check which does a second check for DDS (ideal for optimized standalones)
				bool bFoundTextureToLoad = false;
				std::string sFoundFinalPathAndFilename = "";
				std::string sTextureFileName;
				bool bWickedMaterialActive = IsWickedMaterialActive(pMesh);
				if (bWickedMaterialActive)
				{
					// Use wicked material from fpe.
					bool bFound = false;
					//PE: Optimize by hit rate.
					cstr sBaseColor = WickedGetBaseColorName();
					if (sFoundTexturePath.size() <= 0)
					{
						//PE: Better hit rate.
						sFoundFinalPathAndFilename = g_pWickedTexturePath + sBaseColor.Get();
						if (WickedCall_TextureFileExistPrefDDS((LPSTR)sFoundFinalPathAndFilename.c_str()) == 0)
						{
							sFoundFinalPathAndFilename = sFoundTexturePath + sBaseColor.Get();
							if (WickedCall_TextureFileExistPrefDDS((LPSTR)sFoundFinalPathAndFilename.c_str()) == 0)
								sFoundFinalPathAndFilename = sBaseColor.Get();
							else
								bFound = true;
						}
						else
							bFound = true;
					}
					else
					{
						sFoundFinalPathAndFilename = sFoundTexturePath + sBaseColor.Get();
						if (WickedCall_TextureFileExistPrefDDS((LPSTR)sFoundFinalPathAndFilename.c_str()) == 0)
						{
							sFoundFinalPathAndFilename = g_pWickedTexturePath + sBaseColor.Get();
							if (WickedCall_TextureFileExistPrefDDS((LPSTR)sFoundFinalPathAndFilename.c_str()) == 0)
								sFoundFinalPathAndFilename = sBaseColor.Get();
							else
								bFound = true;
						}
						else
							bFound = true;
					}
					if (bFound || WickedCall_TextureFileExistPrefDDS((LPSTR)sFoundFinalPathAndFilename.c_str()) == 1)
					{
						if (pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].resource) //PE: Delete first if already active.
						{
							pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].resource = nullptr;
							pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name = "";
							pObjectMaterial->SetDirty();
							wiJobSystem::context ctx;
							wiJobSystem::Wait(ctx);
						}

						pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name = sFoundFinalPathAndFilename;
						pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name);
						if (!pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].resource)
						{
							//PE: If prefer dds and got png in filename it fails, try dds version.
							char texturename[MAX_PATH];
							strcpy(texturename, sFoundFinalPathAndFilename.c_str());
							int iLen = strlen(texturename);
							if (iLen > 4 &&
								texturename[iLen - 3] == 'p' ||
								texturename[iLen - 3] == 'P')
							{
								texturename[iLen - 3] = 'd';
								texturename[iLen - 2] = 'd';
								texturename[iLen - 1] = 's';
								pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name = texturename;
								pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name);
							}
						}
						if (pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].resource)
						{
							//PE: save full path as g_pWickedTexturePath is lost later.
							strcpy(pMesh->pTextures[0].pName, sFoundFinalPathAndFilename.c_str());

							//TODO: Get AlphaRef.
							float fAlphaRef = WickedGetAlphaRef();
							if (fAlphaRef < 0.0) fAlphaRef = 1.0f;
							pObjectMaterial->SetAlphaRef(fAlphaRef);

							//Normalmap.
							if (sFoundTexturePath.size() <= 0)
							{
								//PE: Best hit rate.
								sFoundFinalPathAndFilename = g_pWickedTexturePath + WickedGetNormalName().Get();
								if (WickedCall_TextureFileExistPrefDDS((LPSTR)sFoundFinalPathAndFilename.c_str()) == 0)
								{
									sFoundFinalPathAndFilename = WickedGetNormalName().Get();
								}
							}
							else
							{
								sFoundFinalPathAndFilename = sFoundTexturePath + WickedGetNormalName().Get();
								if (WickedCall_TextureFileExistPrefDDS((LPSTR)sFoundFinalPathAndFilename.c_str()) == 0)
								{
									sFoundFinalPathAndFilename = g_pWickedTexturePath + WickedGetNormalName().Get();
									if (WickedCall_TextureFileExistPrefDDS((LPSTR)sFoundFinalPathAndFilename.c_str()) == 0)
										sFoundFinalPathAndFilename = WickedGetNormalName().Get();
								}
							}
							if (pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource) //PE: Delete first if already active.
							{
								pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource = nullptr;
								pObjectMaterial->textures[MaterialComponent::NORMALMAP].name = "";
								pObjectMaterial->SetDirty();
								wiJobSystem::context ctx;
								wiJobSystem::Wait(ctx);
							}

							pObjectMaterial->textures[MaterialComponent::NORMALMAP].name = sFoundFinalPathAndFilename;
							pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::NORMALMAP].name);
							if (!pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource)
							{
								//PE: If prefer dds and got png in filename it fails, try dds version.
								char texturename[MAX_PATH];
								strcpy(texturename, sFoundFinalPathAndFilename.c_str());
								int iLen = strlen(texturename);
								if (iLen > 4 &&
									texturename[iLen - 3] == 'p' ||
									texturename[iLen - 3] == 'P')
								{
									texturename[iLen - 3] = 'd';
									texturename[iLen - 2] = 'd';
									texturename[iLen - 1] = 's';
									pObjectMaterial->textures[MaterialComponent::NORMALMAP].name = texturename;
									pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::NORMALMAP].name);
								}
							}

							if (pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource)
							{
								//Set normal intensity.
								pObjectMaterial->SetNormalMapStrength(WickedGetNormalStrength());
							}
							else
							{
								pObjectMaterial->textures[MaterialComponent::NORMALMAP].name = ""; //Prevent wicked from reloading image.
							}

							//Surface.
							if (sFoundTexturePath.size() <= 0)
							{
								//PE: Best hit rate.
								sFoundFinalPathAndFilename = g_pWickedTexturePath + WickedGetSurfaceName().Get();
								if (WickedCall_TextureFileExistPrefDDS((LPSTR)sFoundFinalPathAndFilename.c_str()) == 0)
								{
									sFoundFinalPathAndFilename = WickedGetSurfaceName().Get();
								}
							}
							else
							{
								sFoundFinalPathAndFilename = sFoundTexturePath + WickedGetSurfaceName().Get();
								if (WickedCall_TextureFileExistPrefDDS((LPSTR)sFoundFinalPathAndFilename.c_str()) == 0)
								{
									sFoundFinalPathAndFilename = g_pWickedTexturePath + WickedGetSurfaceName().Get();
									if (WickedCall_TextureFileExistPrefDDS((LPSTR)sFoundFinalPathAndFilename.c_str()) == 0)
										sFoundFinalPathAndFilename = WickedGetSurfaceName().Get();
								}
							}

							if (pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource) //PE: Delete first if already active.
							{
								pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource = nullptr;
								pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name = "";
								pObjectMaterial->SetDirty();
								wiJobSystem::context ctx;
								wiJobSystem::Wait(ctx);
							}

							pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name = sFoundFinalPathAndFilename;
							pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name);
							if (!pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource)
							{
								//PE: If prefer dds and got png in filename it fails, try dds version.
								char texturename[MAX_PATH];
								strcpy(texturename, sFoundFinalPathAndFilename.c_str());
								int iLen = strlen(texturename);
								if (iLen > 4 &&
									texturename[iLen - 3] == 'p' ||
									texturename[iLen - 3] == 'P')
								{
									texturename[iLen - 3] = 'd';
									texturename[iLen - 2] = 'd';
									texturename[iLen - 1] = 's';
									pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name = texturename;
									pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name);
								}
							}

							if (pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource)
							{
								//Set roughness,metalness intensity.
								pObjectMaterial->SetRoughness(WickedGetRoughnessStrength());
								pObjectMaterial->SetMetalness(WickedGetMetallnessStrength());

								// also enable AO from surface map
								pObjectMaterial->SetOcclusionEnabled_Primary(true);
								pObjectMaterial->SetOcclusionEnabled_Secondary(false);
							}
							else
							{
								pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name = "";
							}

							// Parallax Occlusion Mapping (if HEIGHT TEXTURE used)
							bool bPOMShaderRequired = false;
							sFoundFinalPathAndFilename = sFoundTexturePath + WickedGetDisplacementName().Get();
							if (WickedCall_TextureFileExistPrefDDS((LPSTR)sFoundFinalPathAndFilename.c_str()) == 0)
							{
								sFoundFinalPathAndFilename = g_pWickedTexturePath + WickedGetDisplacementName().Get();
								if (WickedCall_TextureFileExistPrefDDS((LPSTR)sFoundFinalPathAndFilename.c_str()) == 0)
									sFoundFinalPathAndFilename = WickedGetDisplacementName().Get();
							}
							if (pObjectMaterial->textures[MaterialComponent::DISPLACEMENTMAP].resource)
							{
								pObjectMaterial->textures[MaterialComponent::DISPLACEMENTMAP].resource = nullptr;
								pObjectMaterial->textures[MaterialComponent::DISPLACEMENTMAP].name = "";
								pObjectMaterial->SetDirty();
								wiJobSystem::context ctx;
								wiJobSystem::Wait(ctx);
							}

							pObjectMaterial->textures[MaterialComponent::DISPLACEMENTMAP].name = sFoundFinalPathAndFilename;
							pObjectMaterial->textures[MaterialComponent::DISPLACEMENTMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::DISPLACEMENTMAP].name);
							if (!pObjectMaterial->textures[MaterialComponent::DISPLACEMENTMAP].resource)
							{
								//PE: If prefer dds and got png in filename it fails, try dds version.
								char texturename[MAX_PATH];
								strcpy(texturename, sFoundFinalPathAndFilename.c_str());
								int iLen = strlen(texturename);
								if (iLen > 4 &&
									texturename[iLen - 3] == 'p' ||
									texturename[iLen - 3] == 'P')
								{
									texturename[iLen - 3] = 'd';
									texturename[iLen - 2] = 'd';
									texturename[iLen - 1] = 's';
									pObjectMaterial->textures[MaterialComponent::DISPLACEMENTMAP].name = texturename;
									pObjectMaterial->textures[MaterialComponent::DISPLACEMENTMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::DISPLACEMENTMAP].name);
								}
							}

							if (pObjectMaterial->textures[MaterialComponent::DISPLACEMENTMAP].resource)
							{
								pObjectMaterial->parallaxOcclusionMapping = 0.05f;
								bPOMShaderRequired = true;
							}
							else
							{
								pObjectMaterial->textures[MaterialComponent::DISPLACEMENTMAP].name = "";
							}

							//Set emissive colors before map.
							DWORD dwEmmisiveColor = WickedGetEmmisiveColor();
							DWORD dwBaseColor = WickedGetBaseColor();
							if (dwBaseColor != -1)
							{
								pMesh->mMaterial.Diffuse.r = ((dwBaseColor & 0xff000000) >> 24) / 255.0f;;
								pMesh->mMaterial.Diffuse.g = ((dwBaseColor & 0x00ff0000) >> 16) / 255.0f;
								pMesh->mMaterial.Diffuse.b = ((dwBaseColor & 0x0000ff00) >> 8) / 255.0f;
								pMesh->mMaterial.Diffuse.a = (dwBaseColor & 0x000000ff) / 255.0f;
								WickedCall_SetMeshMaterial(pMesh,true);
							}

							//Emissive.
							if (sFoundTexturePath.size() <= 0)
							{
								//PE: Best hit rate.
								sFoundFinalPathAndFilename = g_pWickedTexturePath + WickedGetEmissiveName().Get();
								if (WickedCall_TextureFileExistPrefDDS((LPSTR)sFoundFinalPathAndFilename.c_str()) == 0)
								{
									//PE: Check not needed sFoundTexturePath empty.
									sFoundFinalPathAndFilename = WickedGetEmissiveName().Get();
								}
							}
							else
							{
								//PE: Get a crash here ?
								std::string ename = WickedGetEmissiveName().Get();
								sFoundFinalPathAndFilename = sFoundTexturePath;
								sFoundFinalPathAndFilename = sFoundFinalPathAndFilename + ename;
								if (WickedCall_TextureFileExistPrefDDS((LPSTR)sFoundFinalPathAndFilename.c_str()) == 0)
								{
									sFoundFinalPathAndFilename = g_pWickedTexturePath + WickedGetEmissiveName().Get();
									if (WickedCall_TextureFileExistPrefDDS((LPSTR)sFoundFinalPathAndFilename.c_str()) == 0)
										sFoundFinalPathAndFilename = WickedGetEmissiveName().Get();
								}
							}
							if (pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource) //PE: Delete first if already active.
							{
								pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource = nullptr;
								pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = "";
								pObjectMaterial->SetDirty();
								wiJobSystem::context ctx;
								wiJobSystem::Wait(ctx);
							}

							pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = sFoundFinalPathAndFilename;
							pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name);
							float fEmissive = WickedGetEmissiveStrength();
							if (!pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource)
							{
								//PE: If prefer dds and got png in filename it fails, try dds version.
								char texturename[MAX_PATH];
								strcpy(texturename, sFoundFinalPathAndFilename.c_str());
								int iLen = strlen(texturename);
								if (iLen > 4 &&
									texturename[iLen - 3] == 'p' ||
									texturename[iLen - 3] == 'P')
								{
									texturename[iLen - 3] = 'd';
									texturename[iLen - 2] = 'd';
									texturename[iLen - 1] = 's';
									pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = texturename;
									pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name);
								}
							}

							if (pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource)
							{
								//Set Emissive intensity.
								pObjectMaterial->SetEmissiveStrength(fEmissive);

								//Change default emmisive color if needed.
								if (dwEmmisiveColor == -1)
								{
									pMesh->mMaterial.Emissive.r = 1.0f;
									pMesh->mMaterial.Emissive.g = 1.0f;
									pMesh->mMaterial.Emissive.b = 1.0f;
									WickedCall_SetMeshMaterial(pMesh, false);
								}

							}
							else
							{
								pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = "";
							}

							//PE: Moved here , We cant setup Emissive color before Emissive texture.
							//PE: Always use dwEmmisiveColor if bWickedMaterialActive.
							{
								pMesh->mMaterial.Emissive.r = ((dwEmmisiveColor & 0xff000000) >> 24) / 255.0f;;
								pMesh->mMaterial.Emissive.g = ((dwEmmisiveColor & 0x00ff0000) >> 16) / 255.0f;
								pMesh->mMaterial.Emissive.b = ((dwEmmisiveColor & 0x0000ff00) >> 8) / 255.0f;
								pMesh->mMaterial.Emissive.a = (dwEmmisiveColor & 0x000000ff) / 255.0f;

								WickedCall_SetMeshMaterial(pMesh, false);
							}

							//PE: Special object settings.
							bool bTransparent = WickedGetTransparent();
							if (bTransparent)
							{
								pObjectMaterial->userBlendMode = BLENDMODE_ALPHA;
								pObjectMaterial->SetDirty();
							}
							else
							{
								pObjectMaterial->userBlendMode = BLENDMODE_OPAQUE;
								pObjectMaterial->SetDirty();
							}

							bool bDoubleSided = WickedDoubleSided();
							if (bDoubleSided)
								mesh->SetDoubleSided(true);
							else
								mesh->SetDoubleSided(false);

							float fRenderOrderBias = WickedRenderOrderBias();
							WickedCall_SetRenderOrderBias(pMesh, fRenderOrderBias);

							int iCustomShaderID = WickedCustomShaderID();
							bool bValid = true;
							if (iCustomShaderID == 5 && (bDoubleSided || pestrcasestr(pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name.c_str(), "eyeglasses") )) //|| pObjectMaterial->GetBlendMode() == BLENDMODE_ALPHA)
							{
								pObjectMaterial->customShaderID = -1;
								bValid = false;
							}
							if (bValid)
							{
								float iCustomShaderParam1 = WickedCustomShaderParam1();
								float iCustomShaderParam2 = WickedCustomShaderParam2();
								float iCustomShaderParam3 = WickedCustomShaderParam3();
								float iCustomShaderParam4 = WickedCustomShaderParam4();
								float iCustomShaderParam5 = WickedCustomShaderParam5();
								float iCustomShaderParam6 = WickedCustomShaderParam6();
								float iCustomShaderParam7 = WickedCustomShaderParam7();
								pObjectMaterial->customShaderID = iCustomShaderID;
								pObjectMaterial->customShaderParam1 = iCustomShaderParam1;
								pObjectMaterial->customShaderParam2 = iCustomShaderParam2;
								pObjectMaterial->customShaderParam3 = iCustomShaderParam3;
								pObjectMaterial->customShaderParam4 = iCustomShaderParam4;
								pObjectMaterial->customShaderParam5 = iCustomShaderParam5;
								pObjectMaterial->customShaderParam6 = iCustomShaderParam6;
								pObjectMaterial->customShaderParam7 = iCustomShaderParam7;
							}
							bool bPlanerReflection = WickedPlanerReflection();
							if (bPlanerReflection)
							{
								pObjectMaterial->shaderType = MaterialComponent::SHADERTYPE_PBR_PLANARREFLECTION;
							}
							else
							{
								if (pObjectMaterial->parallaxOcclusionMapping > 0.0f)
									pObjectMaterial->shaderType = MaterialComponent::SHADERTYPE_PBR_PARALLAXOCCLUSIONMAPPING;
								else
									pObjectMaterial->shaderType = MaterialComponent::SHADERTYPE_PBR;
							}

							bool bCastShadows = WickedGetCastShadows();
							if (bCastShadows)
							{
								pObjectMaterial->SetCastShadow(true);
							}
							else
							{
								pObjectMaterial->SetCastShadow(false);
							}

							float fReflectance = WickedGetReflectance();
							pObjectMaterial->SetReflectance(fReflectance);

							pObjectMaterial->SetDirty();

						}
						else
						{
							//PE: Use alpha ref from material.
							float fAlphaRef = WickedGetAlphaRef();
							if (fAlphaRef < 0.0) fAlphaRef = 1.0f;
							pObjectMaterial->SetAlphaRef(fAlphaRef);

							//Wicked material failed  , use old way.
							pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name = ""; //Prevent wicked form trying to reload image.
							bWickedMaterialActive = false;

							//PE: Apply special settings even if not wicked material texture is set.
							bool bTransparent = WickedGetTransparent();
							if (bTransparent)
							{
								pObjectMaterial->userBlendMode = BLENDMODE_ALPHA;
								pObjectMaterial->SetDirty();
							}
							else
							{
								pObjectMaterial->userBlendMode = BLENDMODE_OPAQUE;
								pObjectMaterial->SetDirty();
							}

							bool bDoubleSided = WickedDoubleSided();
							if (bDoubleSided)
								mesh->SetDoubleSided(true);
							else
								mesh->SetDoubleSided(false);

							float fRenderOrderBias = WickedRenderOrderBias();
							WickedCall_SetRenderOrderBias(pMesh, fRenderOrderBias);

							int iCustomShaderID = WickedCustomShaderID();
							bool bValid = true;
							if (iCustomShaderID == 5 && (bDoubleSided || pestrcasestr(pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name.c_str(), "eyeglasses") )) //|| pObjectMaterial->GetBlendMode() == BLENDMODE_ALPHA
							{
								pObjectMaterial->customShaderID = -1;
								bValid = false;
							}
							if (bValid)
							{
								float iCustomShaderParam1 = WickedCustomShaderParam1();
								float iCustomShaderParam2 = WickedCustomShaderParam2();
								float iCustomShaderParam3 = WickedCustomShaderParam3();
								float iCustomShaderParam4 = WickedCustomShaderParam4();
								float iCustomShaderParam5 = WickedCustomShaderParam5();
								float iCustomShaderParam6 = WickedCustomShaderParam6();
								float iCustomShaderParam7 = WickedCustomShaderParam7();
								pObjectMaterial->customShaderID = iCustomShaderID;
								pObjectMaterial->customShaderParam1 = iCustomShaderParam1;
								pObjectMaterial->customShaderParam2 = iCustomShaderParam2;
								pObjectMaterial->customShaderParam3 = iCustomShaderParam3;
								pObjectMaterial->customShaderParam4 = iCustomShaderParam4;
								pObjectMaterial->customShaderParam5 = iCustomShaderParam5;
								pObjectMaterial->customShaderParam6 = iCustomShaderParam6;
								pObjectMaterial->customShaderParam7 = iCustomShaderParam7;
							}
							bool bPlanerReflection = WickedPlanerReflection();
							if (bPlanerReflection)
							{
								pObjectMaterial->shaderType = MaterialComponent::SHADERTYPE_PBR_PLANARREFLECTION;
							}
							else
							{
								if (pObjectMaterial->parallaxOcclusionMapping > 0.0f)
									pObjectMaterial->shaderType = MaterialComponent::SHADERTYPE_PBR_PARALLAXOCCLUSIONMAPPING;
								else
									pObjectMaterial->shaderType = MaterialComponent::SHADERTYPE_PBR;
							}

							bool bCastShadows = WickedGetCastShadows();
							if (bCastShadows)
							{
								pObjectMaterial->SetCastShadow(true);
							}
							else
							{
								pObjectMaterial->SetCastShadow(false);
							}

							float fReflectance = WickedGetReflectance();
							pObjectMaterial->SetReflectance(fReflectance);

							pObjectMaterial->SetDirty();

						}
					}
					else
					{
						//PE: Use alpha ref from material.
						float fAlphaRef = WickedGetAlphaRef();
						if (fAlphaRef < 0.0) fAlphaRef = 1.0f;
						pObjectMaterial->SetAlphaRef(fAlphaRef);

						//Wicked material failed  , use old way.
						bWickedMaterialActive = false;

						//PE: Apply special settings even if not wicked material texture is set.
						bool bTransparent = WickedGetTransparent();
						if (bTransparent)
						{
							pObjectMaterial->userBlendMode = BLENDMODE_ALPHA;
							pObjectMaterial->SetDirty();
						}
						else
						{
							pObjectMaterial->userBlendMode = BLENDMODE_OPAQUE;
							pObjectMaterial->SetDirty();
						}

						bool bDoubleSided = WickedDoubleSided();
						if (bDoubleSided)
							mesh->SetDoubleSided(true);
						else
							mesh->SetDoubleSided(false);

						float fRenderOrderBias = WickedRenderOrderBias();
						WickedCall_SetRenderOrderBias(pMesh, fRenderOrderBias);

						int iCustomShaderID = WickedCustomShaderID();
						bool bValid = true;
						if (iCustomShaderID == 5 && (bDoubleSided || pestrcasestr(pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name.c_str(), "eyeglasses") )) //|| pObjectMaterial->GetBlendMode() == BLENDMODE_ALPHA
						{
							pObjectMaterial->customShaderID = -1;
							bValid = false;
						}
						if (bValid)
						{
							float iCustomShaderParam1 = WickedCustomShaderParam1();
							float iCustomShaderParam2 = WickedCustomShaderParam2();
							float iCustomShaderParam3 = WickedCustomShaderParam3();
							float iCustomShaderParam4 = WickedCustomShaderParam4();
							float iCustomShaderParam5 = WickedCustomShaderParam5();
							float iCustomShaderParam6 = WickedCustomShaderParam6();
							float iCustomShaderParam7 = WickedCustomShaderParam7();
							pObjectMaterial->customShaderID = iCustomShaderID;
							pObjectMaterial->customShaderParam1 = iCustomShaderParam1;
							pObjectMaterial->customShaderParam2 = iCustomShaderParam2;
							pObjectMaterial->customShaderParam3 = iCustomShaderParam3;
							pObjectMaterial->customShaderParam4 = iCustomShaderParam4;
							pObjectMaterial->customShaderParam5 = iCustomShaderParam5;
							pObjectMaterial->customShaderParam6 = iCustomShaderParam6;
							pObjectMaterial->customShaderParam7 = iCustomShaderParam7;
						}

						bool bPlanerReflection = WickedPlanerReflection();
						if (bPlanerReflection)
						{
							pObjectMaterial->shaderType = MaterialComponent::SHADERTYPE_PBR_PLANARREFLECTION;
						}
						else
						{
							if (pObjectMaterial->parallaxOcclusionMapping > 0.0f)
								pObjectMaterial->shaderType = MaterialComponent::SHADERTYPE_PBR_PARALLAXOCCLUSIONMAPPING;
							else
								pObjectMaterial->shaderType = MaterialComponent::SHADERTYPE_PBR;
						}

						bool bCastShadows = WickedGetCastShadows();
						if (bCastShadows)
						{
							pObjectMaterial->SetCastShadow(true);
						}
						else
						{
							pObjectMaterial->SetCastShadow(false);
						}

						float fReflectance = WickedGetReflectance();
						pObjectMaterial->SetReflectance(fReflectance);

						pObjectMaterial->SetDirty();

					}
				}

				if (!bWickedMaterialActive)
				{
					// skip normal, surface and emissive PBR Ready Constructions if already loaded in
					bool bGotNormalTexture = false;
					bool bGotSurfaceTexture = false;
					bool bGotEmissiveTexture = false;

					if (pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].resource) //PE: Delete first if already active.
					{
						pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].resource = nullptr;
						pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name = "";
						pObjectMaterial->SetDirty();
						wiJobSystem::context ctx;
						wiJobSystem::Wait(ctx);
					}

					// go through all permutations until we find the texture
					for (int findit = 0; findit <= 5; findit++)
					{
						if (findit == 0) { sFoundFinalPathAndFilename = sFoundTexturePath + sFoundTextureFilename + sFoundTextureType; }
						if (findit == 1) { sFoundFinalPathAndFilename = g_pWickedTexturePath + sFoundTextureFilename + sFoundTextureType; }
						if (findit == 2) { sFoundTextureType = ".dds"; sFoundFinalPathAndFilename = sFoundTexturePath + sFoundTextureFilename + sFoundTextureType; }
						if (findit == 3) { sFoundTextureType = ".dds"; sFoundFinalPathAndFilename = g_pWickedTexturePath + sFoundTextureFilename + sFoundTextureType; }
						if (findit == 4) { sFoundTextureType = ".png"; sFoundFinalPathAndFilename = sFoundTexturePath + sFoundTextureFilename + sFoundTextureType; }
						if (findit == 5) { sFoundTextureType = ".png"; sFoundFinalPathAndFilename = g_pWickedTexturePath + sFoundTextureFilename + sFoundTextureType; }

						pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name = sFoundFinalPathAndFilename;
						pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name);
						if (pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].resource)
						{
							// found the texture file location and type
							// carried in sFoundFinalPathAndFilename
							bFoundTextureToLoad = true;

							//PE: For "CloneObject" we need to update. pMesh->pTextures[0].pName
							//PE: To the full path as g_pWickedTexturePath is lost later.
							strcpy(pMesh->pTextures[0].pName, sFoundFinalPathAndFilename.c_str());

							break;
						}
						else
						{
							pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name = "";
						}
					}

					if ( pMesh->dwTextureCount > GG_MESH_TEXTURE_NORMAL && *(pMesh->pTextures[GG_MESH_TEXTURE_NORMAL].pName) )
					{
						// Normal texture
						if (pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource) // Delete first if already active.
						{
							pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource = nullptr;
							pObjectMaterial->textures[MaterialComponent::NORMALMAP].name = "";
							pObjectMaterial->SetDirty();
							wiJobSystem::context ctx;
							wiJobSystem::Wait(ctx);
						}
						pObjectMaterial->textures[MaterialComponent::NORMALMAP].name = pMesh->pTextures[GG_MESH_TEXTURE_NORMAL].pName;
						if (!WickedCall_TextureFileExist((char*)pObjectMaterial->textures[MaterialComponent::NORMALMAP].name.c_str())) pObjectMaterial->textures[MaterialComponent::NORMALMAP].name = "";
						else
						{
							pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::NORMALMAP].name);
							bGotNormalTexture = true;
						}
					}

					if ( pMesh->dwTextureCount > GG_MESH_TEXTURE_SURFACE && *(pMesh->pTextures[GG_MESH_TEXTURE_SURFACE].pName) )
					{
						// Ambient occlusion texture
						if (pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource) // Delete first if already active.
						{
							pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource = nullptr;
							pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name = "";
							pObjectMaterial->SetDirty();
							wiJobSystem::context ctx;
							wiJobSystem::Wait(ctx);
						}
						pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name = pMesh->pTextures[GG_MESH_TEXTURE_SURFACE].pName;
						if (!WickedCall_TextureFileExist((char*)pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name.c_str())) 
							pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name = "";
						else
						{
							pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name);
							pObjectMaterial->SetOcclusionEnabled_Primary(true);
							pObjectMaterial->SetOcclusionEnabled_Secondary(false);
							bGotSurfaceTexture = true;
						}
					}
					if ( pMesh->dwTextureCount > GG_MESH_TEXTURE_EMISSIVE && *(pMesh->pTextures[GG_MESH_TEXTURE_EMISSIVE].pName) )
					{
						// Emissive texture
						if (pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource) // Delete first if already active.
						{
							pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource = nullptr;
							pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = "";
							pObjectMaterial->SetDirty();
							wiJobSystem::context ctx;
							wiJobSystem::Wait(ctx);
						}
						pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = pMesh->pTextures[GG_MESH_TEXTURE_EMISSIVE].pName;
						if (!WickedCall_TextureFileExist((char*)pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name.c_str())) pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = "";
						else
						{
							pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name);
							bGotEmissiveTexture = true;
						}
					}

					if ( pMesh->bTransparency )
						pObjectMaterial->userBlendMode = BLENDMODE_ALPHA;

					// default emissive is off (when not custom material)
					pMesh->mMaterial.Emissive.r = 0.0f;
					pMesh->mMaterial.Emissive.g = 0.0f;
					pMesh->mMaterial.Emissive.b = 0.0f;
					WickedCall_SetMeshMaterial(pMesh, false);

					// if found and loaded base texture, continue with rest
					if (bFoundTextureToLoad == true)
					{
						// default texture format is DDS (if not already determined)
						if (sFoundTextureType == "") sFoundTextureType = ".dds";

						// have a backup format in case PNG/DDS twizzles happening in source asset!
						std::string sAltTextureType = ".dds";
						if (sFoundTextureType == ".dds") sAltTextureType = ".png";

						// determine if filename is ready for PBR additions, or is regular 'nonPBR' full filename
						bool bPBRReady = false;
						char pDetectUnderscoreColor[MAX_PATH];
						strcpy(pDetectUnderscoreColor, sFoundFinalPathAndFilename.c_str());
						//pDetectUnderscoreColor[strlen(pDetectUnderscoreColor) - 4] = 0; // extension might be more than 4 characters (.jpeg)
						char* pExt = strrchr( pDetectUnderscoreColor, '.' );
						if ( pExt ) *pExt = 0;
						if (strnicmp(pDetectUnderscoreColor + strlen(pDetectUnderscoreColor) - 6, "_color", 6) == NULL) bPBRReady = true;

						// apply various PBR textures to mesh material
						if (bPBRReady == true)
						{
							// Remove the _color.xxx part
							char pTrimFinalTextureFilenameBase[MAX_PATH];
							strcpy(pTrimFinalTextureFilenameBase, sFoundFinalPathAndFilename.c_str());
							pTrimFinalTextureFilenameBase[strlen(pTrimFinalTextureFilenameBase) - 10] = 0;
							sTextureFilenameBase = pTrimFinalTextureFilenameBase;

							// PBR Color already loaded, what about normal
							if (bGotNormalTexture == false)
							{
								// PBR Normal texture
								if (pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource) //PE: Delete first if already active.
								{
									pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource = nullptr;
									pObjectMaterial->textures[MaterialComponent::NORMALMAP].name = "";
									pObjectMaterial->SetDirty();
									wiJobSystem::context ctx;
									wiJobSystem::Wait(ctx);
								}
								pObjectMaterial->textures[MaterialComponent::NORMALMAP].name = sTextureFilenameBase + "_normal" + sFoundTextureType;
								if (!WickedCall_TextureFileExist((char*)pObjectMaterial->textures[MaterialComponent::NORMALMAP].name.c_str())) pObjectMaterial->textures[MaterialComponent::NORMALMAP].name = sTextureFilenameBase + "_normal" + sAltTextureType;
								pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::NORMALMAP].name);
								if (!pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource)
								{
									pObjectMaterial->textures[MaterialComponent::NORMALMAP].name = "";
								}
							}

							// If SURFACE texture not present, create it
							if (bGotSurfaceTexture == false && (!pObjectMaterial->IsUsingVertexColors() || pMesh->iReservedForFuture > 10 ))
							{
								// PBR Surface texture
								if (pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource) //PE: Delete first if already active.
								{
									pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource = nullptr;
									pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name = "";
									pObjectMaterial->SetDirty();
									wiJobSystem::context ctx;
									wiJobSystem::Wait(ctx);
								}
								//LB: breaks when importer model has a PNG for the surface texture when importing
								//PE: Surface must be dds, So make sure we always save as .dds, we can still merge from .png ...
								//std::string surfaceTexFile = sTextureFilenameBase + "_surface" + ".dds";
								//pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name = surfaceTexFile;
								pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name = sTextureFilenameBase + "_surface" + sFoundTextureType;
								if (!WickedCall_TextureFileExist((char*)pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name.c_str())) pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name = sTextureFilenameBase + "_surface" + sAltTextureType;
								pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name);
								std::string surfaceTexFile = "";
								if (!pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource)
								{
									// could not load DDS or PNG surface during the import, fall back and make one
									pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name = "";
									surfaceTexFile = sTextureFilenameBase + "_surface" + ".dds";
								}
								LPSTR pSurfaceTexFile = (char*)surfaceTexFile.c_str();
								if (pSurfaceTexFile && strlen(pSurfaceTexFile)>0 && !WickedCall_TextureFileExist(pSurfaceTexFile))
								{
									//PE: It should save to the docwrite folder in the correct location ?.
									//PE: We have relative path here, so the newSurfaceFileTemp check dont work, without resolving it first.
									char resolve[MAX_PATH];
									strcpy(resolve, pSurfaceTexFile);
									GG_GetRealPath(resolve, 1);
									pSurfaceTexFile = resolve;

									// surface file location must be temp if not in MAX folder or GameGuruApps folder
									char newSurfaceFileTemp[MAX_PATH];
									GG_SetWritablesToRoot(true);
									strcpy(newSurfaceFileTemp, GG_GetWritePath());
									GG_SetWritablesToRoot(false);
									if (strnicmp (pSurfaceTexFile, g_rootFolder.c_str(), strlen(g_rootFolder.c_str())) != NULL
										&& strnicmp (pSurfaceTexFile, newSurfaceFileTemp, strlen(newSurfaceFileTemp)) != NULL)
									{
										// surface should not be created outside MAX folders (unwelcome)
										// so use our temporary file area (importer would then copy these when saving object)
										char fullTextureName[MAX_PATH];
										char stripTextureName[MAX_PATH];
										strcpy(stripTextureName, "import_generate");
										strcpy(fullTextureName, (char*)sTextureFilenameBase.c_str());
										for (int n = strlen(fullTextureName) - 1; n > 0; n--)
										{
											if (fullTextureName[n] == '\\' || fullTextureName[n] == '/')
											{
												strcpy(stripTextureName, fullTextureName + n + 1);
												break;
											}
										}
										strcat(newSurfaceFileTemp, "imported_models\\");
										strcat(newSurfaceFileTemp, stripTextureName);
										strcat(newSurfaceFileTemp, "_surface.dds");
										surfaceTexFile = newSurfaceFileTemp;
										pSurfaceTexFile = (char*)surfaceTexFile.c_str();
										pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name = surfaceTexFile;
									}

									// create surface texture from PBR texture set provided
									std::string sTextureAO = sTextureFilenameBase + "_ao" + sFoundTextureType;
									std::string sTextureGloss = sTextureFilenameBase + "_gloss" + sFoundTextureType;
									std::string sTextureMetalness = sTextureFilenameBase + "_metalness" + sFoundTextureType;
									if (!WickedCall_TextureFileExist((char*)sTextureAO.c_str())) sTextureAO = sTextureFilenameBase + "_ao" + sAltTextureType;
									if (!WickedCall_TextureFileExist((char*)sTextureGloss.c_str())) sTextureGloss = sTextureFilenameBase + "_gloss" + sAltTextureType;
									if (!WickedCall_TextureFileExist((char*)sTextureMetalness.c_str())) sTextureMetalness = sTextureFilenameBase + "_metalness" + sAltTextureType;
									ImageCreateSurfaceTexture(pSurfaceTexFile, (char*)sTextureAO.c_str(), (char*)sTextureGloss.c_str(), (char*)sTextureMetalness.c_str());
									WickedCall_ForgetTextureFiles();

									// and assign this surface to DBO mesh along with channel info (used by importer and other code)
									if (pMesh->dwTextureCount < GG_MESH_TEXTURE_SURFACE)
									{
										//PE: Realloc we get a heap errors here.
										//PE: And are generating random crashes from everywhere.
										extern bool EnsureTextureStageValid(sMesh* pMesh, int iTextureStage);
										EnsureTextureStageValid(pMesh, GG_MESH_TEXTURE_SURFACE);
									}

									strcpy (pMesh->pTextures[GG_MESH_TEXTURE_OCCLUSION].pName, pSurfaceTexFile);
									pMesh->pTextures[GG_MESH_TEXTURE_OCCLUSION].channelMask = (0 << 4) + (15);
									strcpy (pMesh->pTextures[GG_MESH_TEXTURE_ROUGHNESS].pName, pSurfaceTexFile);
									pMesh->pTextures[GG_MESH_TEXTURE_OCCLUSION].channelMask = (1 << 4) + (15);
									strcpy (pMesh->pTextures[GG_MESH_TEXTURE_METALNESS].pName, pSurfaceTexFile);
									pMesh->pTextures[GG_MESH_TEXTURE_OCCLUSION].channelMask = (2 << 4) + (15);
								}

								// PBR Surface texture
								pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name);
								if (pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource)
								{
									pObjectMaterial->roughness = 1;
									pObjectMaterial->metalness = 1;
									pObjectMaterial->SetOcclusionEnabled_Primary(true);
									pObjectMaterial->SetOcclusionEnabled_Secondary(false);
								}
							}

							// PBR emissive
							if ( bGotEmissiveTexture == false )
							{
								if (pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource) //PE: Delete first if already active.
								{
									pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource = nullptr;
									pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = "";
									pObjectMaterial->SetDirty();
									wiJobSystem::context ctx;
									wiJobSystem::Wait(ctx);
								}
								pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = sTextureFilenameBase + "_emissive" + sFoundTextureType;
								if (!WickedCall_TextureFileExist((char*)pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name.c_str())) pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = sTextureFilenameBase + "_emissive" + sAltTextureType;
								pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name);
								if (pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource)
								{
									//PE: We need a default emissiveColor for anything to illume.
									pMesh->mMaterial.Emissive.r = 1.0f;
									pMesh->mMaterial.Emissive.g = 1.0f;
									pMesh->mMaterial.Emissive.b = 1.0f;
									pObjectMaterial->emissiveColor.x = pMesh->mMaterial.Emissive.r;
									pObjectMaterial->emissiveColor.y = pMesh->mMaterial.Emissive.g;
									pObjectMaterial->emissiveColor.z = pMesh->mMaterial.Emissive.b;

									// this ensures we do not wipe out previously set emissive strength set inside FPE!
									pObjectMaterial->emissiveColor.w = pMesh->mMaterial.Emissive.a;
									if (pObjectMaterial->emissiveColor.w == 0) pObjectMaterial->emissiveColor.w = 1.0f;
								}
								else
								{
									pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = sTextureFilenameBase + "_illum" + sFoundTextureType;
									if (!WickedCall_TextureFileExist((char*)pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name.c_str())) pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = sTextureFilenameBase + "_illum" + sAltTextureType;
									pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name);
									if (pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource)
									{
										//PE: We need a default emissiveColor for anything to illume.
										pMesh->mMaterial.Emissive.r = 1.0f;
										pMesh->mMaterial.Emissive.g = 1.0f;
										pMesh->mMaterial.Emissive.b = 1.0f;
										pObjectMaterial->emissiveColor.x = pMesh->mMaterial.Emissive.r;
										pObjectMaterial->emissiveColor.y = pMesh->mMaterial.Emissive.g;
										pObjectMaterial->emissiveColor.z = pMesh->mMaterial.Emissive.b;

										// this ensures we do not wipe out previously set emissive strength set inside FPE!
										pObjectMaterial->emissiveColor.w = pMesh->mMaterial.Emissive.a;
										if (pObjectMaterial->emissiveColor.w == 0) pObjectMaterial->emissiveColor.w = 1.0f;
									}
									else
									{
										pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = sTextureFilenameBase + "_illumination" + sFoundTextureType;
										if (!WickedCall_TextureFileExist((char*)pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name.c_str())) pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = sTextureFilenameBase + "_illumination" + sAltTextureType;
										pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name);
										if (pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource)
										{
											//PE: We need a default emissiveColor for anything to illume.
											pMesh->mMaterial.Emissive.r = 1.0f;
											pMesh->mMaterial.Emissive.g = 1.0f;
											pMesh->mMaterial.Emissive.b = 1.0f;
											pObjectMaterial->emissiveColor.x = pMesh->mMaterial.Emissive.r;
											pObjectMaterial->emissiveColor.y = pMesh->mMaterial.Emissive.g;
											pObjectMaterial->emissiveColor.z = pMesh->mMaterial.Emissive.b;

											// this ensures we do not wipe out previously set emissive strength set inside FPE!
											pObjectMaterial->emissiveColor.w = pMesh->mMaterial.Emissive.a;
											if (pObjectMaterial->emissiveColor.w == 0) pObjectMaterial->emissiveColor.w = 1.0f;
										}
										else
										{
											//Try old DNS I
											pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = sTextureFilenameBase + "_i" + sFoundTextureType;
											if (!WickedCall_TextureFileExist((char*)pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name.c_str())) pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = sTextureFilenameBase + "_i" + sAltTextureType;
											pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name);
											if (pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource)
											{
												//PE: We need a default emissiveColor for anything to illume.
												pMesh->mMaterial.Emissive.r = 1.0f;
												pMesh->mMaterial.Emissive.g = 1.0f;
												pMesh->mMaterial.Emissive.b = 1.0f;
												pObjectMaterial->emissiveColor.x = pMesh->mMaterial.Emissive.r;
												pObjectMaterial->emissiveColor.y = pMesh->mMaterial.Emissive.g;
												pObjectMaterial->emissiveColor.z = pMesh->mMaterial.Emissive.b;

												// this ensures we do not wipe out previously set emissive strength set inside FPE!
												pObjectMaterial->emissiveColor.w = pMesh->mMaterial.Emissive.a;
												if (pObjectMaterial->emissiveColor.w == 0) pObjectMaterial->emissiveColor.w = 1.0f;
											}
											else
											{
												//PE: Wicked will retry loading images if the name is set and got no resource, so clear it.
												pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = ""; //Prevent wicked from trying to reload.
											}
										}
									}
								}
							}
						}
						else
						{
							// very old DNS texture support - Diffuse sorted, but need normal and [what to do with old specular]
							bool bDNSReady = false;
							if (strnicmp(pDetectUnderscoreColor + strlen(pDetectUnderscoreColor) - 2, "_d", 2) == NULL) bDNSReady = true;
							if (bDNSReady == true)
							{
								// Remove the _D.xxx part
								char pTrimFinalTextureFilenameBase[MAX_PATH];
								strcpy(pTrimFinalTextureFilenameBase, sFoundFinalPathAndFilename.c_str());
								pTrimFinalTextureFilenameBase[strlen(pTrimFinalTextureFilenameBase) - 6] = 0;
								sTextureFilenameBase = pTrimFinalTextureFilenameBase;

								// Normal texture
								if (pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource) //PE: Delete first if already active.
								{
									pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource = nullptr;
									pObjectMaterial->textures[MaterialComponent::NORMALMAP].name = "";
									pObjectMaterial->SetDirty();
									wiJobSystem::context ctx;
									wiJobSystem::Wait(ctx);
								}
								pObjectMaterial->textures[MaterialComponent::NORMALMAP].name = sTextureFilenameBase + "_n" + sFoundTextureType;
								if (!WickedCall_TextureFileExist((char*)pObjectMaterial->textures[MaterialComponent::NORMALMAP].name.c_str())) pObjectMaterial->textures[MaterialComponent::NORMALMAP].name = sTextureFilenameBase + "_n" + sAltTextureType;
								pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::NORMALMAP].name);
								if (!pObjectMaterial->textures[MaterialComponent::NORMALMAP].resource)
								{
									pObjectMaterial->textures[MaterialComponent::NORMALMAP].name = "";
								}

								// Surface texture
								if (pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource) //PE: Delete first if already active.
								{
									pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource = nullptr;
									pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name = "";
									pObjectMaterial->SetDirty();
									wiJobSystem::context ctx;
									wiJobSystem::Wait(ctx);
								}
								pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name = sTextureFilenameBase + "_surface" + ".dds";
								if (!WickedCall_TextureFileExist((char*)pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name.c_str()))
								{
									std::string sTextureGloss = sTextureFilenameBase + "_s" + sFoundTextureType;
									std::string sTextureMetalness = sTextureFilenameBase + "_s" + sFoundTextureType;
									if (!WickedCall_TextureFileExist((char*)sTextureGloss.c_str())) sTextureGloss = sTextureFilenameBase + "_s" + sAltTextureType;
									if (!WickedCall_TextureFileExist((char*)sTextureMetalness.c_str())) sTextureMetalness = sTextureFilenameBase + "_s" + sAltTextureType;
									LPSTR pSurfaceTexFile = (char*)pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name.c_str();
									ImageCreateSurfaceTexture(pSurfaceTexFile, NULL, (char*)sTextureGloss.c_str(), (char*)sTextureMetalness.c_str());
									WickedCall_ForgetTextureFiles();

									if (pMesh->dwTextureCount < GG_MESH_TEXTURE_SURFACE)
									{
										//PE: Realloc we get a heap errors here.
										//PE: And are generating random crashes from everywhere.
										extern bool EnsureTextureStageValid(sMesh* pMesh, int iTextureStage);
										EnsureTextureStageValid(pMesh, GG_MESH_TEXTURE_SURFACE);

									}

									// and assign this surface to DBO mesh along with channel info (used by importer and other code)
									strcpy ( pMesh->pTextures[GG_MESH_TEXTURE_OCCLUSION].pName, pSurfaceTexFile);
									pMesh->pTextures[GG_MESH_TEXTURE_OCCLUSION].channelMask = (0 << 4) + (15);
									strcpy ( pMesh->pTextures[GG_MESH_TEXTURE_ROUGHNESS].pName, pSurfaceTexFile);
									pMesh->pTextures[GG_MESH_TEXTURE_OCCLUSION].channelMask = (1 << 4) + (15);
									strcpy ( pMesh->pTextures[GG_MESH_TEXTURE_METALNESS].pName, pSurfaceTexFile);
									pMesh->pTextures[GG_MESH_TEXTURE_OCCLUSION].channelMask = (2 << 4) + (15);
								}
								pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name);
								if (pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource)
								{
									pObjectMaterial->roughness = 1;
									pObjectMaterial->metalness = 1;
									pObjectMaterial->SetOcclusionEnabled_Primary(true);
									pObjectMaterial->SetOcclusionEnabled_Secondary(false);
								}
								else
								{
									pObjectMaterial->textures[MaterialComponent::SURFACEMAP].name = "";
								}

								//Try old DNS I
								pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = sTextureFilenameBase + "_i" + sFoundTextureType;
								if (!WickedCall_TextureFileExist((char*)pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name.c_str())) pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = sTextureFilenameBase + "_i" + sAltTextureType;
								pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name);
								if (pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource)
								{
									pObjectMaterial->SetEmissiveStrength(1.0f);
								}
								else
								{
									pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = "";
								}
							}
						}

						// special flag which moves base color to emissive so surface will be the same
						// no matter which angle it is viewed at or what lights are nearby (smoke, muzzle flashes)
						if (g_iWickedPutInEmissiveMode > 0)
						{
							// emissive override
							if (pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource)
							{
								pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource = nullptr;
								pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = "";
								pObjectMaterial->SetDirty();
								wiJobSystem::context ctx;
								wiJobSystem::Wait(ctx);
							}
							pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name;
							pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource = pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].resource;
							if (!pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource)
							{
								pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = "";
							}
							pObjectMaterial->SetEmissiveStrength(1.0f);
						}

						// ensure material refs updated for rendering
						pObjectMaterial->SetDirty();
					}
				}

				// an entity's mesh with no surface map draws as if it had a neutral one, rough and not metal, scaled by its roughness
				// strength (the .fpe's or the placement's, 1 unless set) as a surface map is above. It stayed at roughness 0, glossy,
				// whatever the strength; or, when a _color texture's cousin names were set but its .fpe names no surface map, at
				// metalness 1 with no map to scale it, which draws a model nearly black (the Shanty-town Silo)
				extern int g_iWickedEntityId;
				if (g_iWickedEntityId >= 0 && !pObjectMaterial->textures[MaterialComponent::SURFACEMAP].resource)
				{
					pObjectMaterial->SetRoughness(WickedGetRoughnessStrength());
					pObjectMaterial->SetMetalness(0.0f);
				}
			}
		}
	}
}

void WickedCall_TextureObjectAsEmissive(sObject* pObject)
{
	for (int iMeshIndex = 0; iMeshIndex < pObject->iMeshCount; iMeshIndex++)
	{
		sMesh* pMesh = pObject->ppMeshList[iMeshIndex];
		if (pMesh)
		{
			WickedSetMeshNumber(iMeshIndex);
			WickedCall_SetAsEmissiveMaterial(pMesh);
		}
	}
}

void WickedCall_SetAsEmissiveMaterial(sMesh* pMesh)
{
	if (pMesh)
	{
		// get wicked meshID
		wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
		if (mesh)
		{
			// get material from mesh
			uint64_t materialEntity = mesh->subsets[0].materialID;
			wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
			if (pObjectMaterial)
			{
				// steal the base texture and give it to the emissive
				pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name;
				pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource = WickedCall_LoadImage(pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name);

				// set base color to black
				pMesh->mMaterial.Diffuse.r = 0;
				pMesh->mMaterial.Diffuse.g = 0;
				pMesh->mMaterial.Diffuse.b = 0;
				pMesh->mMaterial.Diffuse.a = 0;
				pObjectMaterial->SetBaseColor(XMFLOAT4(pMesh->mMaterial.Diffuse.r, pMesh->mMaterial.Diffuse.g, pMesh->mMaterial.Diffuse.b, pMesh->mMaterial.Diffuse.a));

				// set emissve to white
				pMesh->mMaterial.Emissive.r = 1;
				pMesh->mMaterial.Emissive.g = 1;
				pMesh->mMaterial.Emissive.b = 1;
				pMesh->mMaterial.Emissive.a = 1;
				pObjectMaterial->SetEmissiveColor(XMFLOAT4(pMesh->mMaterial.Emissive.r, pMesh->mMaterial.Emissive.g, pMesh->mMaterial.Emissive.b, pMesh->mMaterial.Emissive.a));

				// ensure material refs updated for rendering
				pObjectMaterial->SetDirty();
			}
		}
	}
}

void WickedCall_SetReflectance(sMesh* pMesh, float fReflectance)
{
	if (pMesh)
	{
		wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
		if (mesh)
		{
			// get material from mesh
			uint64_t materialEntity = mesh->subsets[0].materialID;
			wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
			if (pObjectMaterial)
			{
				pObjectMaterial->reflectance = fReflectance;
			}
		}
	}
}

void WickedCall_SetObjectReflectance(sObject* pObject, float fReflectance)
{
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
		if (pObject->ppMeshList[iM])
			WickedCall_SetReflectance(pObject->ppMeshList[iM], fReflectance);
}

float WickedCall_GetObjectReflectance(sObject* pObject)
{
	float fReflectance = 0.0f;
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		sMesh* pMesh = pObject->ppMeshList[iM];
		if (pMesh)
		{
			wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
			if (mesh)
			{
				uint64_t materialEntity = mesh->subsets[0].materialID;
				wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
				if (pObjectMaterial)
				{
					fReflectance = pObjectMaterial->reflectance;
					break;
				}
			}
		}
	}
	return fReflectance;
}

void WickedCall_SetMeshCullmode(sMesh* pMesh)
{
	if (pMesh)
	{
		// get wicked meshID
		wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
		if (mesh)
		{
			if(pMesh->iCullMode > 0)
				mesh->SetDoubleSided(false);
			else
				mesh->SetDoubleSided(true);
		}
	}
}

void WickedCall_SetObjectCullmode(sObject* pObject)
{
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
		WickedCall_SetMeshCullmode(pObject->ppMeshList[iM]);
}

void WickedCall_SetObjectDoubleSided(sObject* pObject, bool bDoubleSided)
{
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		sMesh* pMesh = pObject->ppMeshList[iM];
		if (pMesh)
		{
			wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
			if (mesh)
			{
				mesh->SetDoubleSided(bDoubleSided);
			}
		}
	}
}

bool WickedCall_GetObjectDoubleSided(sObject* pObject)
{
	bool bDoubleSided = false;
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		sMesh* pMesh = pObject->ppMeshList[iM];
		if (pMesh)
		{
			wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
			if (mesh)
			{
				bDoubleSided = mesh->IsDoubleSided();
				break;
			}
		}
	}
	return bDoubleSided;
}

void WickedCall_SetMeshTransparent(sMesh* pMesh)
{
	if (pMesh)
	{
		// get wicked meshID
		wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
		if (mesh)
		{
			// get material from mesh
			uint64_t materialEntity = mesh->subsets[0].materialID;
			wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
			if (pObjectMaterial)
			{
				if (pMesh->bTransparency)
					pObjectMaterial->userBlendMode = BLENDMODE_ALPHA;
				else
					pObjectMaterial->userBlendMode = BLENDMODE_OPAQUE;
				pObjectMaterial->IsDirty();
			}
		}
	}
}

void WickedCall_SetObjectTransparent(sObject* pObject)
{
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		//Respect per mesh transparancy.
		if (pObject->ppMeshList[iM])
		{
			WickedSetMeshNumber(iM);
			bool bWickedMaterialActive = IsWickedMaterialActive(pObject->ppMeshList[iM]);
			if (bWickedMaterialActive)
			{
				bool bTransparent = WickedGetTransparent();
				if (bTransparent)
				{
					pObject->ppMeshList[iM]->bTransparency = true;
				}
			}
			WickedCall_SetMeshTransparent(pObject->ppMeshList[iM]);
		}
	}
}

void WickedCall_SetMeshDisableDepth(sMesh* pMesh, bool bDisable)
{
	if (pMesh)
	{
		wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
		if (mesh)
		{
			uint64_t materialEntity = mesh->subsets[0].materialID;
			wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
			if (pObjectMaterial)
			{
				if (bDisable == true)
				{
					pObjectMaterial->userBlendMode = BLENDMODE_FORCEDEPTH;
					pObjectMaterial->shaderType = MaterialComponent::SHADERTYPE_WEAPON;
					pObjectMaterial->SetDoubleSided(true);
				}
				else
				{
					pObjectMaterial->userBlendMode = BLENDMODE_OPAQUE;
					pObjectMaterial->SetDoubleSided(false);
				}
				pObjectMaterial->IsDirty();
			}
		}
	}
}

void WickedCall_SetObjectDisableDepth(sObject* pObject, bool bDisable)
{
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		if (pObject->ppMeshList[iM])
		{
			WickedCall_SetMeshDisableDepth(pObject->ppMeshList[iM], bDisable);
		}
	}
	if (bDisable == false)
	{
		// additionally restore if object transparent or opaque, and doublesided(cull mode)
		WickedCall_SetObjectTransparent(pObject);
		WickedCall_SetObjectCullmode(pObject);
	}
}

std::string WickedCall_GetAllTexturesUsed(sObject* pObject)
{
	std::string sTmp = "";
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		sMesh* pMesh = pObject->ppMeshList[iM];
		if (pMesh)
		{
			wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
			if (mesh)
			{
				// get material from mesh
				uint64_t materialEntity = mesh->subsets[0].materialID;
				wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
				if (pObjectMaterial)
				{
					for (int i = 0; i < MaterialComponent::TEXTURESLOT_COUNT; i++)
					{
						//Extract textures.
						if (pObjectMaterial->textures[i].resource)
						{
							if (pObjectMaterial->textures[i].name.length() > 0)
							{
								const char *pestrcasestr(const char *arg1, const char *arg2);
								if( !pestrcasestr(sTmp.c_str(), pObjectMaterial->textures[i].name.c_str()) )
									sTmp += pObjectMaterial->textures[i].name + "|";
							}
						}
					}
				}
			}
		}
	}
	return sTmp;
}

void WickedCall_SetMeshAlpha(sMesh* pMesh, float fPercentage)
{
	if (pMesh)
	{
		// get wicked meshID
		wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
		if (mesh)
		{
			// get material from mesh
			uint64_t materialEntity = mesh->subsets[0].materialID;
			wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
			if (pObjectMaterial)
			{
				pObjectMaterial->SetOpacity(fPercentage/100.0);
				pObjectMaterial->IsDirty();
			}
		}
	}
}

LPSTR WickedCall_GetMeshMaterialName(sMesh* pMesh)
{
	LPSTR pName = NULL;
	if (pMesh)
	{
		// get wicked meshID
		wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
		if (mesh)
		{
			// get material from mesh
			uint64_t materialEntity = mesh->subsets[0].materialID;
			wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
			if (pObjectMaterial)
			{
				// return a pointer to the material basecolor name (used to determine if a successful texture was loaded)
				// in place of the old method of checking the iImageID which now may be zero
				if ( pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].resource )
					pName = (LPSTR)pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name.c_str();
			}
		}
	}
	return pName;
}

void WickedCall_GetFrameWorldPos(sFrame* pFrame, float* pfX, float* pfY, float* pfZ)
{
	if (pFrame)
	{
		uint64_t wickedobjindex = pFrame->wickedobjindex;
		wiScene::TransformComponent* pFrameTransform = wiScene::GetScene().transforms.GetComponent(wickedobjindex);
		if (pFrameTransform)
		{
			*pfX = pFrameTransform->GetPosition().x;
			*pfY = pFrameTransform->GetPosition().y;
			*pfZ = pFrameTransform->GetPosition().z;
		}
	}
}

void WickedCall_GetGluedLimbWorldPos(sObject* pObject, int iLimbID, float* pfX, float* pfY, float* pfZ)
{
	int iObjectParent = pObject->position.iGluedToObj;
	sObject* GetObjectData(int iID);
	sObject* pGluedTo = GetObjectData(iObjectParent);
	if (pGluedTo)
	{
		sFrame* pFrame = pObject->ppFrameList[0];
		if (iLimbID < pObject->iFrameCount) pFrame = pObject->ppFrameList[iLimbID];
		uint64_t wickedobjindex = pFrame->wickedobjindex;
		wiScene::TransformComponent* pFrameTransform = wiScene::GetScene().transforms.GetComponent(wickedobjindex);
		if (pFrameTransform)
		{
			wiScene::TransformComponent transform;
			transform.ClearTransform();
			transform.Translate(XMFLOAT3(0, 0, 0));
			transform.RotateRollPitchYaw(XMFLOAT3(0, 0, 0));
			transform.UpdateTransform_Parented(*pFrameTransform);
			*pfX = transform.GetPosition().x;
			*pfY = transform.GetPosition().y;
			*pfZ = transform.GetPosition().z;
		}
	}
}

void WickedCall_GetLimbDataEx(sObject* pObject, int iLimbID, bool bAdjustLimb, float fX, float fY, float fZ, float fAX, float fAY, float fAZ, float* pX, float* pY, float* pZ, float* pQAX, float* pQAY, float* pQAZ, float* pQAW)
{
	if ( pObject )
	{
		sFrame* pFrame = pObject->ppFrameList[iLimbID];
		if ( pFrame )
		{
			uint64_t iFrameWickedObjectNumber = pFrame->wickedobjindex;
			if (iFrameWickedObjectNumber > 0)
			{
				// set a transform for the object
				wiScene::TransformComponent* pTransform = wiScene::GetScene().transforms.GetComponent(iFrameWickedObjectNumber);
				if (pObject->position.bCustomWorldMatrix == false)
				{
					if (bAdjustLimb)
					{
						wiScene::TransformComponent transform;
						transform.ClearTransform();
						transform.Translate(XMFLOAT3(fX, fY, fZ));
						transform.RotateRollPitchYaw(XMFLOAT3(fAX, fAY, fAZ));
						//PE: Optimizing this is hitting TransformComponent::GetLocalMatrix() heavy.
						transform.UpdateTransform_Parented(*pTransform);
						*pX = transform.GetPosition().x;
						*pY = transform.GetPosition().y;
						*pZ = transform.GetPosition().z;
						if (pQAX)
						{
							*pQAX = transform.GetRotation().x;
							*pQAY = transform.GetRotation().y;
							*pQAZ = transform.GetRotation().z;
							*pQAW = transform.GetRotation().w;
						}
					}
					else
					{
						*pX = pTransform->GetPosition().x;
						*pY = pTransform->GetPosition().y;
						*pZ = pTransform->GetPosition().z;
						if (pQAX)
						{
							*pQAX = pTransform->GetRotation().x;
							*pQAY = pTransform->GetRotation().y;
							*pQAZ = pTransform->GetRotation().z;
							*pQAW = pTransform->GetRotation().w;
						}
					}
				}
			}
		}
	}
}

void WickedCall_GetLimbLocalPosAndRot(sObject* pObject, int iLimbID, float* pX, float* pY, float* pZ, float* pQAX, float* pQAY, float* pQAZ, float* pQAW)
{
	if (pObject)
	{
		sFrame* pFrame = pObject->ppFrameList[iLimbID];
		if (pFrame)
		{
			uint64_t iFrameWickedObjectNumber = pFrame->wickedobjindex;
			if (iFrameWickedObjectNumber > 0)
			{
				// set a transform for the object
				wiScene::TransformComponent* pTransform = wiScene::GetScene().transforms.GetComponent(iFrameWickedObjectNumber);
				*pX = pTransform->translation_local.x;
				*pY = pTransform->translation_local.y;
				*pZ = pTransform->translation_local.z;
				*pQAX = pTransform->rotation_local.x;
				*pQAY = pTransform->rotation_local.y;
				*pQAZ = pTransform->rotation_local.z;
				*pQAW = pTransform->rotation_local.w;
			}
		}
	}
}

// GG: a limb's local position, rotation and scale (10 floats) and its world matrix (16 floats, row by row) as last
// updated; a limb with no transform gets no turn or move
void WickedCall_GetLimbLocalAndWorld(sObject* pObject, int iLimbID, float* pLocal, float* pWorld)
{
	const float fNone[10] = { 0, 0, 0, 0, 0, 0, 1, 1, 1, 1 };
	for (int i = 0; i < 10; i++) pLocal[i] = fNone[i];
	XMStoreFloat4x4((XMFLOAT4X4*)pWorld, XMMatrixIdentity());
	if (!pObject || iLimbID < 0 || iLimbID >= pObject->iFrameCount) return;
	sFrame* pFrame = pObject->ppFrameList[iLimbID];
	if (!pFrame || pFrame->wickedobjindex == 0) return;
	TransformComponent* pTransform = wiScene::GetScene().transforms.GetComponent(pFrame->wickedobjindex);
	if (!pTransform) return;
	pLocal[0] = pTransform->translation_local.x;
	pLocal[1] = pTransform->translation_local.y;
	pLocal[2] = pTransform->translation_local.z;
	pLocal[3] = pTransform->rotation_local.x;
	pLocal[4] = pTransform->rotation_local.y;
	pLocal[5] = pTransform->rotation_local.z;
	pLocal[6] = pTransform->rotation_local.w;
	pLocal[7] = pTransform->scale_local.x;
	pLocal[8] = pTransform->scale_local.y;
	pLocal[9] = pTransform->scale_local.z;
	*(XMFLOAT4X4*)pWorld = pTransform->world;
}

// GG: every limb's world matrix (16 floats each, row by row) with the object's animation at a frame, worked out apart
// from the scene, which it leaves as it is. A limb the animation moves takes its channels' values at that frame (as
// the animation update samples them, its fixed frames kept), the rest their locals as given (pMadeLocals, 10 floats
// each); a limb whose parent is no limb hangs from where that parent was when pMadeLocals and pMadeWorlds were taken.
// False when the object has no animation
bool WickedCall_GetLimbWorldsAtFrame(sObject* pObject, float fFrame, const float* pMadeLocals, const float* pMadeWorlds, float* pWorlds)
{
	if (!pObject || !pObject->pAnimationSet || pObject->iFrameCount <= 0) return false;
	Scene& scene = wiScene::GetScene();
	AnimationComponent* pAnim = scene.animations.GetComponent(pObject->pAnimationSet->wickedanimentityindex);
	if (!pAnim) return false;
	const int iLimbs = pObject->iFrameCount;
	std::vector<XMFLOAT3> translation(iLimbs), scale(iLimbs);
	std::vector<XMFLOAT4> rotation(iLimbs);
	std::unordered_map<Entity, int> limbOf;
	for (int i = 0; i < iLimbs; i++)
	{
		const float* pLocal = pMadeLocals + (i * 10);
		translation[i] = XMFLOAT3(pLocal[0], pLocal[1], pLocal[2]);
		rotation[i] = XMFLOAT4(pLocal[3], pLocal[4], pLocal[5], pLocal[6]);
		scale[i] = XMFLOAT3(pLocal[7], pLocal[8], pLocal[9]);
		sFrame* pFrame = pObject->ppFrameList[i];
		if (pFrame && pFrame->wickedobjindex > 0) limbOf[pFrame->wickedobjindex] = i;
	}

	// each channel's value at the frame, from the keys either side of it (a cubic spline's values without its tangents)
	for (const AnimationComponent::AnimationChannel& channel : pAnim->channels)
	{
		if (channel.path == AnimationComponent::AnimationChannel::Path::WEIGHTS) continue;
		std::unordered_map<Entity, int>::iterator it = limbOf.find(channel.target);
		if (it == limbOf.end()) continue;
		if (channel.samplerIndex < 0 || channel.samplerIndex >= (int)pAnim->samplers.size()) continue;
		const AnimationComponent::AnimationSampler& sampler = pAnim->samplers[channel.samplerIndex];
		const AnimationDataComponent* pData = scene.animation_datas.GetComponent(sampler.data);
		if (!pData || pData->keyframe_times.empty()) continue;
		const int iKeys = (int)pData->keyframe_times.size();
		int iRight = 0;
		while (iRight < iKeys && pData->keyframe_times[iRight] < fFrame) iRight++;
		if (iRight >= iKeys) iRight = iKeys - 1;
		int iLeft = std::max(0, iRight - 1);
		if (channel.iUsePreFrame >= 10000 && channel.path == AnimationComponent::AnimationChannel::Path::ROTATION)
		{
			iLeft = std::min(channel.iUsePreFrame - 10000, iKeys - 1);
			iRight = iLeft;
		}
		float fT = 0;
		if (iLeft != iRight && sampler.mode != AnimationComponent::AnimationSampler::Mode::STEP)
		{
			float fSpan = pData->keyframe_times[iRight] - pData->keyframe_times[iLeft];
			if (fSpan > 0) fT = std::min(std::max((fFrame - pData->keyframe_times[iLeft]) / fSpan, 0.0f), 1.0f);
		}
		const bool bCubic = (sampler.mode == AnimationComponent::AnimationSampler::Mode::CUBICSPLINE);
		const int iStride = bCubic ? 3 : 1;
		const int iOffset = bCubic ? 1 : 0;
		const int iWidth = (channel.path == AnimationComponent::AnimationChannel::Path::ROTATION) ? 4 : 3;
		if (pData->keyframe_data.size() < (size_t)(((iRight * iStride) + iOffset + 1) * iWidth)) continue;
		const float* pLeft = pData->keyframe_data.data() + (((iLeft * iStride) + iOffset) * iWidth);
		const float* pRight = pData->keyframe_data.data() + (((iRight * iStride) + iOffset) * iWidth);
		int iLimb = it->second;
		if (channel.path == AnimationComponent::AnimationChannel::Path::ROTATION)
		{
			XMVECTOR vRotation = XMQuaternionNormalize(XMQuaternionSlerp(XMLoadFloat4((const XMFLOAT4*)pLeft), XMLoadFloat4((const XMFLOAT4*)pRight), fT));
			XMStoreFloat4(&rotation[iLimb], vRotation);
		}
		else
		{
			XMVECTOR vValue = XMVectorLerp(XMLoadFloat3((const XMFLOAT3*)pLeft), XMLoadFloat3((const XMFLOAT3*)pRight), fT);
			if (channel.path == AnimationComponent::AnimationChannel::Path::TRANSLATION) XMStoreFloat3(&translation[iLimb], vValue);
			else XMStoreFloat3(&scale[iLimb], vValue);
		}
	}

	// each limb's world from its parent's, as the hierarchy update makes it, parents first
	std::vector<char> done(iLimbs, 0);
	for (int iPass = 0; iPass < iLimbs; iPass++)
	{
		bool bAny = false;
		for (int i = 0; i < iLimbs; i++)
		{
			if (done[i]) continue;
			sFrame* pFrame = pObject->ppFrameList[i];
			XMMATRIX world;
			if (!pFrame || pFrame->wickedobjindex == 0)
			{
				world = XMLoadFloat4x4((const XMFLOAT4X4*)(pMadeWorlds + (i * 16)));
			}
			else
			{
				int iParent = -1;
				HierarchyComponent* pHierarchy = scene.hierarchy.GetComponent(pFrame->wickedobjindex);
				if (pHierarchy)
				{
					std::unordered_map<Entity, int>::iterator itParent = limbOf.find(pHierarchy->parentID);
					if (itParent != limbOf.end()) iParent = itParent->second;
				}
				if (iParent >= 0 && !done[iParent]) continue;
				XMMATRIX local = XMMatrixScalingFromVector(XMLoadFloat3(&scale[i])) * XMMatrixRotationQuaternion(XMLoadFloat4(&rotation[i])) * XMMatrixTranslationFromVector(XMLoadFloat3(&translation[i]));
				XMMATRIX parentWorld;
				if (iParent >= 0)
				{
					parentWorld = XMLoadFloat4x4((const XMFLOAT4X4*)(pWorlds + (iParent * 16)));
				}
				else
				{
					const float* pLocal = pMadeLocals + (i * 10);
					XMMATRIX madeLocal = XMMatrixScaling(pLocal[7], pLocal[8], pLocal[9]) * XMMatrixRotationQuaternion(XMVectorSet(pLocal[3], pLocal[4], pLocal[5], pLocal[6])) * XMMatrixTranslation(pLocal[0], pLocal[1], pLocal[2]);
					parentWorld = XMMatrixInverse(nullptr, madeLocal) * XMLoadFloat4x4((const XMFLOAT4X4*)(pMadeWorlds + (i * 16)));
				}
				world = local * parentWorld;
			}
			XMStoreFloat4x4((XMFLOAT4X4*)(pWorlds + (i * 16)), world);
			done[i] = 1;
			bAny = true;
		}
		if (!bAny) break;
	}
	for (int i = 0; i < iLimbs; i++)
		if (!done[i]) memcpy(pWorlds + (i * 16), pMadeWorlds + (i * 16), sizeof(float) * 16);
	return true;
}

void WickedCall_GetLimbData(sObject* pObject, int iLimbID, float* pX, float* pY, float* pZ, float* pQAX, float* pQAY, float* pQAZ, float* pQAW)
{
	WickedCall_GetLimbDataEx(pObject, iLimbID, false, 0, 0, 0, 0, 0, 0, pX, pY, pZ, pQAX, pQAY, pQAZ, pQAW);
}

void WickedCall_UpdateMeshVertexData(sMesh* pDBOMesh)
{
	WickedCall_UpdateMeshVertexData(pDBOMesh, false);
}

// bNormals also copies the normals (the positions and UVs are always copied)
void WickedCall_UpdateMeshVertexData(sMesh* pDBOMesh, bool bNormals)
{
	if (pDBOMesh)
	{
		wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pDBOMesh->wickedmeshindex);
		if (mesh)
		{
			// for now, we are only interested in updating the UV data from the original to the wicked mesh
			sOffsetMap offsetMap;
			GetFVFOffsetMapFixedForBones(pDBOMesh, &offsetMap);

			//PE: The size can change in phyics debug drawer so:
			if(offsetMap.dwZ > 0 && mesh->vertex_positions.size() != pDBOMesh->dwVertexCount)
				mesh->vertex_positions.resize(pDBOMesh->dwVertexCount);
			if (offsetMap.dwTU[0] > 0 && mesh->vertex_uvset_0.size() != pDBOMesh->dwVertexCount)
				mesh->vertex_uvset_0.resize(pDBOMesh->dwVertexCount);
			if (offsetMap.dwNZ > 0 && mesh->vertex_normals.size() != pDBOMesh->dwVertexCount)
				mesh->vertex_normals.resize(pDBOMesh->dwVertexCount);

			for (size_t v = 0; v < pDBOMesh->dwVertexCount; v++)
			{
				if (offsetMap.dwZ > 0)
				{
					XMFLOAT3 pos = XMFLOAT3(0, 0, 0);
					pos.x = *(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwX + (offsetMap.dwSize * v));
					pos.y = *(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwY + (offsetMap.dwSize * v));
					pos.z = *(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwZ + (offsetMap.dwSize * v));
					mesh->vertex_positions[v] = pos;
				}
				if (bNormals && offsetMap.dwNZ > 0)
				{
					XMFLOAT3 normal = XMFLOAT3(0, 0, 0);
					normal.x = *(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwNX + (offsetMap.dwSize * v));
					normal.y = *(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwNY + (offsetMap.dwSize * v));
					normal.z = *(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwNZ + (offsetMap.dwSize * v));
					mesh->vertex_normals[v] = normal;
				}
				if (offsetMap.dwTU[0] > 0)
				{
					XMFLOAT2 tex = XMFLOAT2(0, 0);
					tex.x = *(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwTU[0] + (offsetMap.dwSize * v));
					tex.y = *(float*)((float*)pDBOMesh->pVertexData + offsetMap.dwTV[0] + (offsetMap.dwSize * v));
					mesh->vertex_uvset_0[v] = tex;
				}
			}
			mesh->CreateRenderData();
		}
	}
}

void WickedCall_SetObjectAlpha(sObject* pObject, float fPercentage)
{
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		WickedSetMeshNumber(iM);
		WickedCall_SetMeshAlpha(pObject->ppMeshList[iM], fPercentage);
	}
}

float WickedCall_GetObjectAlpha(sObject* pObject)
{
	float fPercentage = 1.0f;
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		sMesh* pMesh = pObject->ppMeshList[iM];
		if (pMesh)
		{
			wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
			if (mesh)
			{
				uint64_t materialEntity = mesh->subsets[0].materialID;
				wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
				if (pObjectMaterial)
				{
					fPercentage = pObjectMaterial->GetOpacity() * 100.0f;
					break;
				}
			}
		}
	}
	return fPercentage;
}

void WickedCall_SetObjectTransparentDirect(sObject* pObject, bool bTransparent)
{
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		pObject->ppMeshList[iM]->bTransparency = bTransparent;
		WickedCall_SetMeshTransparent(pObject->ppMeshList[iM]);
	}
}
bool WickedCall_GetObjectTransparentDirect(sObject* pObject)
{
	bool bTransparent = false;
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		bTransparent = pObject->ppMeshList[iM]->bTransparency;
		break;
	}
	return bTransparent;
}

void WickedCall_SetObjectBlendMode(sObject* pObject, int iBlendmode)
{
	if (!pObject) return;

	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		if (pObject->ppMeshList[iM])
		{
			wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pObject->ppMeshList[iM]->wickedmeshindex);
			if (mesh)
			{
				uint64_t materialEntity = mesh->subsets[0].materialID;
				wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
				if (pObjectMaterial)
				{
					pObjectMaterial->userBlendMode = (BLENDMODE) iBlendmode;
					pObjectMaterial->SetDirty(true);
				}
			}
		}
	}
}


void WickedCall_SetObjectAlphaRef(sObject* pObject, float fAlphaRef)
{
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
		WickedCall_SetMeshAlphaRef(pObject->ppMeshList[iM], fAlphaRef);
}

float WickedCall_GetObjectAlphaRef(sObject* pObject)
{
	float fAlphaRef = 1.0f;
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		sMesh* pMesh = pObject->ppMeshList[iM];
		if (pMesh)
		{
			// get wicked meshID
			wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
			if (mesh)
			{
				// get material from mesh
				uint64_t materialEntity = mesh->subsets[0].materialID;
				wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
				if (pObjectMaterial)
				{
					fAlphaRef = pObjectMaterial->alphaRef;// GetAlphaRef();
					break;
				}
			}
		}
	}
	return fAlphaRef;
}

void WickedCall_SetMeshAlphaRef(sMesh* pMesh, float fAlphaRef)
{
	if (pMesh)
	{
		// get wicked meshID
		wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
		if (mesh)
		{
			// get material from mesh
			uint64_t materialEntity = mesh->subsets[0].materialID;
			wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
			if (pObjectMaterial)
			{
				pObjectMaterial->SetAlphaRef(fAlphaRef);
			}
		}
	}
}

void WickedCall_SetMeshMaterial ( sMesh* pMesh, bool bForce)
{
	if (pMesh)
	{
		// get wicked meshID
		wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
		if (mesh)
		{
			// get material from mesh
			uint64_t materialEntity = mesh->subsets[0].materialID;
			wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
			if (pObjectMaterial)
			{
				// base color
				bool bWickedMaterialActive = IsWickedMaterialActive(pMesh);
				if (!bForce && bWickedMaterialActive)
				{
					DWORD dwBaseColor = WickedGetBaseColor();
					if (dwBaseColor != -1)
					{
						pMesh->mMaterial.Diffuse.r = ((dwBaseColor & 0xff000000) >> 24) / 255.0f;;
						pMesh->mMaterial.Diffuse.g = ((dwBaseColor & 0x00ff0000) >> 16) / 255.0f;
						pMesh->mMaterial.Diffuse.b = ((dwBaseColor & 0x0000ff00) >> 8) / 255.0f;
						pMesh->mMaterial.Diffuse.a = (dwBaseColor & 0x000000ff) / 255.0f;
					}
					pObjectMaterial->SetBaseColor(XMFLOAT4(pMesh->mMaterial.Diffuse.r, pMesh->mMaterial.Diffuse.g, pMesh->mMaterial.Diffuse.b, pMesh->mMaterial.Diffuse.a));
				}
				else
				{
					pObjectMaterial->SetBaseColor(XMFLOAT4(pMesh->mMaterial.Diffuse.r, pMesh->mMaterial.Diffuse.g, pMesh->mMaterial.Diffuse.b, pMesh->mMaterial.Diffuse.a));
				}

				// emissive color
				//PE: Prevent us for setting emissive color to black ? another way is needed.
				//PE: Only do trick if we dont have any custom material settings.
				if (!bWickedMaterialActive && pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource && (pMesh->mMaterial.Emissive.r + pMesh->mMaterial.Emissive.g + pMesh->mMaterial.Emissive.b) == 0)
				{
					// a trick so that old mesh materials set to black can be seen in new wicked engine
					pObjectMaterial->emissiveColor.x = 1.0f;
					pObjectMaterial->emissiveColor.y = 1.0f;
					pObjectMaterial->emissiveColor.z = 1.0f;
				}
				else 
				{
					// otherwise normally have values set in pMesh->mMaterial
					pObjectMaterial->emissiveColor.x = pMesh->mMaterial.Emissive.r;
					pObjectMaterial->emissiveColor.y = pMesh->mMaterial.Emissive.g;
					pObjectMaterial->emissiveColor.z = pMesh->mMaterial.Emissive.b;
					if (!pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource)
					{
						//PE: emissiveColor.w is used for emissive strength , so dont touch if we have a texture :)
						pObjectMaterial->emissiveColor.w = pMesh->mMaterial.Emissive.a;
					}
				}

				// ensure material refs updated for rendering
				pObjectMaterial->SetDirty();
			}
		}
	}
}

void WickedCall_SetObjectRenderOrderBias(sObject* pObject, float fRenderOrderBias)
{
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		if (pObject->ppFrameList[i]->pMesh)
		{
			sMesh* pMesh = pObject->ppFrameList[i]->pMesh;
			if (pMesh)
			{
				// get wicked meshID
				wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
				if (mesh)
				{
					WickedCall_SetRenderOrderBias(pMesh, fRenderOrderBias);
				}
			}
		}
	}
}

float WickedCall_GetObjectRenderOrderBias(sObject* pObject)
{
	float fRenderOrderBias = 0.0f;
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		sFrame* pFrame = pObject->ppFrameList[i];
		if(pFrame)
		{
			ObjectComponent* object = wiScene::GetScene().objects.GetComponent(pFrame->wickedobjindex);
			if (object)
			{
				fRenderOrderBias = object->GetRenderOrderBiasDistance();
				break;
			}
		}
	}
	return fRenderOrderBias;
}

void WickedCall_SetObjectPlanerReflection(sObject* pObject, bool bPlanerReflection)
{
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		if (pObject->ppFrameList[i]->pMesh)
		{
			sMesh* pMesh = pObject->ppFrameList[i]->pMesh;
			if (pMesh)
			{
				// get wicked meshID
				wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
				if (mesh)
				{
					// get material from mesh
					uint64_t materialEntity = mesh->subsets[0].materialID;
					wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
					if (pObjectMaterial)
					{
						if (bPlanerReflection)
						{
							pObjectMaterial->shaderType = MaterialComponent::SHADERTYPE_PBR_PLANARREFLECTION;
						}
						else
						{
							if(pObjectMaterial->parallaxOcclusionMapping > 0.0f )
								pObjectMaterial->shaderType = MaterialComponent::SHADERTYPE_PBR_PARALLAXOCCLUSIONMAPPING;
							else
								pObjectMaterial->shaderType = MaterialComponent::SHADERTYPE_PBR;
						}
					}
				}
			}
		}
	}
}

bool WickedCall_GetObjectPlanerReflection(sObject* pObject)
{
	bool bPlanerReflection = false;
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		if (pObject->ppFrameList[i]->pMesh)
		{
			sMesh* pMesh = pObject->ppFrameList[i]->pMesh;
			if (pMesh)
			{
				// get wicked meshID
				wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
				if (mesh)
				{
					// get material from mesh
					uint64_t materialEntity = mesh->subsets[0].materialID;
					wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
					if (pObjectMaterial)
					{
						if (pObjectMaterial->shaderType == MaterialComponent::SHADERTYPE_PBR_PLANARREFLECTION)
						{
							bPlanerReflection = true;
							break;
						}
					}
				}
			}
		}
	}
	return bPlanerReflection;
}

bool bActivateStandaloneOutline = false;

void WickedCall_SetObjectOutline(sObject* pObject, float fHighlight)
{
	extern std::vector<int> g_StandaloneObjectHighlightList;
	if (pObject)
	{
		if (ObjectExist(pObject->dwObjectNumber))
		{
			if (fHighlight > 1.1)
			{
				//PE: Keep a list and keep updating them.
				g_StandaloneObjectHighlightList.push_back(pObject->dwObjectNumber);
				bActivateStandaloneOutline = true;
			}
			else if (fHighlight > 0.1)
			{
				//PE: Fire only one time. effect will be lost on next frame.
				WickedCall_DrawObjctBox(pObject, XMFLOAT4(0.8f, 0.8f, 0.8f, 0.8f), false, false);
				bActivateStandaloneOutline = true;
			}
			else
			{
				for (int i = 0; i < g_StandaloneObjectHighlightList.size(); i++)
				{
					if (g_StandaloneObjectHighlightList[i] == pObject->dwObjectNumber)
					{
						g_StandaloneObjectHighlightList.erase(g_StandaloneObjectHighlightList.begin() + i);
						break;
					}
				}
			}
		}
	}
}

bool WickedCall_GetObjectOutline(sObject* pObject)
{
	extern std::vector<int> g_StandaloneObjectHighlightList;
	if (pObject)
	{
		if (ObjectExist(pObject->dwObjectNumber))
		{
			for (int i = 0; i < g_StandaloneObjectHighlightList.size(); i++)
			{
				if (g_StandaloneObjectHighlightList[i] == pObject->dwObjectNumber)
				{
					g_StandaloneObjectHighlightList.erase(g_StandaloneObjectHighlightList.begin() + i);
					return(true);
				}
			}
		}
	}
	return(false);
}

void WickedCall_SetObjectCastShadows(sObject* pObject, bool bCastShadow)
{
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		if (pObject->ppFrameList[i]->pMesh)
		{
			sMesh* pMesh = pObject->ppFrameList[i]->pMesh;
			if (pMesh)
			{
				// get wicked meshID
				wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
				if (mesh)
				{
					// get material from mesh
					uint64_t materialEntity = mesh->subsets[0].materialID;
					wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
					if (pObjectMaterial)
					{
						if (bCastShadow)
							pObjectMaterial->SetCastShadow(true);
						else
							pObjectMaterial->SetCastShadow(false);
					}
				}
			}
		}
	}
}

bool WickedCall_GetObjectCastShadows(sObject* pObject)
{
	bool bCastShadow = true;
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		if (pObject->ppFrameList[i]->pMesh)
		{
			sMesh* pMesh = pObject->ppFrameList[i]->pMesh;
			if (pMesh)
			{
				// get wicked meshID
				wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
				if (mesh)
				{
					// get material from mesh
					uint64_t materialEntity = mesh->subsets[0].materialID;
					wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
					if (pObjectMaterial)
					{
						bCastShadow = pObjectMaterial->IsCastingShadow();// > IsCastingShadow;// IsCastShadow();
						break;
					}
				}
			}
		}
	}
	return bCastShadow;
}

void WickedCall_SetObjectTextureUV(sObject* pObject, float x, float y, float z, float w)
{
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		if (pObject->ppFrameList[i]->pMesh)
		{
			sMesh* pMesh = pObject->ppFrameList[i]->pMesh;
			if (pMesh)
			{
				wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
				if (mesh)
				{
					uint64_t materialEntity = mesh->subsets[0].materialID;
					wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
					if (pObjectMaterial)
					{
						pObjectMaterial->texMulAdd.x = x;
						pObjectMaterial->texMulAdd.y = y;
						pObjectMaterial->texMulAdd.z = z;
						pObjectMaterial->texMulAdd.w = w;
						pObjectMaterial->SetDirty(true);
					}
				}
			}
		}
	}
}

void WickedCall_GetObjectTextureUV(sObject* pObject, float* x, float* y, float* z, float* w)
{
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		if (pObject->ppFrameList[i]->pMesh)
		{
			sMesh* pMesh = pObject->ppFrameList[i]->pMesh;
			if (pMesh)
			{
				wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
				if (mesh)
				{
					uint64_t materialEntity = mesh->subsets[0].materialID;
					wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
					if (pObjectMaterial)
					{
						*x = pObjectMaterial->texMulAdd.x;
						*y = pObjectMaterial->texMulAdd.y;
						*z = pObjectMaterial->texMulAdd.z;
						*w = pObjectMaterial->texMulAdd.w;
					}
				}
			}
		}
	}
}

void WickedCall_SetObjectLightToUnlit(sObject* pObject, int shaderType)
{
	for (int iMesh = 0; iMesh < pObject->iMeshCount; iMesh++)
	{
		sMesh* pMesh = pObject->ppMeshList[iMesh];
		if (pMesh)
		{
			wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
			if (mesh)
			{
				uint64_t materialEntity = mesh->subsets[0].materialID;
				wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
				if (pObjectMaterial)
				{
					pObjectMaterial->SetReflectance(0.0f);
					pObjectMaterial->shaderType = (wiScene::MaterialComponent::SHADERTYPE)shaderType;
					pObjectMaterial->SetDirty(true);
				}
			}
			WickedCall_SetMeshMaterial(pMesh, false);
		}
	}
}

void WickedCall_SetObjectBaseColor(sObject* pObject, int r, int g, int b)
{
	for (int iMesh = 0; iMesh < pObject->iMeshCount; iMesh++)
	{
		sMesh* pMesh = pObject->ppMeshList[iMesh];
		if (pMesh)
		{
			pMesh->mMaterial.Diffuse.r = r / 255.0f;
			pMesh->mMaterial.Diffuse.g = g / 255.0f;
			pMesh->mMaterial.Diffuse.b = b / 255.0f;
			WickedCall_SetMeshMaterial(pMesh,true);
		}
	}
}

void WickedCall_GetObjectBaseColor(sObject* pObject, int* r, int* g, int* b)
{
	for (int iMesh = 0; iMesh < pObject->iMeshCount; iMesh++)
	{
		sMesh* pMesh = pObject->ppMeshList[iMesh];
		if (pMesh)
		{
			*r = pMesh->mMaterial.Diffuse.r * 255.0f;
			*g = pMesh->mMaterial.Diffuse.g * 255.0f;
			*b = pMesh->mMaterial.Diffuse.b * 255.0f;
			break;
		}
	}
}

// each mesh's own copy of its base colour made the same as the material it renders with (ResetEntityMaterial); instanced
// meshes, which use their master object's materials, are left alone
void WickedCall_CopyMaterialColorsToMeshes(sObject* pObject)
{
	if (!pObject || !pObject->ppMeshList) return;
	for (int iMesh = 0; iMesh < pObject->iMeshCount; iMesh++)
	{
		sMesh* pMesh = pObject->ppMeshList[iMesh];
		if (!pMesh || (pMesh->bInstanced && pMesh->wickedmaterialindex == 0 && pMesh->master_wickedmaterialindex > 0)) continue;
		wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
		if (!mesh || mesh->subsets.empty()) continue;
		wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(mesh->subsets[0].materialID);
		if (!pObjectMaterial) continue;
		pMesh->mMaterial.Diffuse.r = pObjectMaterial->baseColor.x;
		pMesh->mMaterial.Diffuse.g = pObjectMaterial->baseColor.y;
		pMesh->mMaterial.Diffuse.b = pObjectMaterial->baseColor.z;
		pMesh->mMaterial.Diffuse.a = pObjectMaterial->baseColor.w;
	}
}

// one mesh's (material slot's) base or emissive colour, 0 to 255, as the object-wide setters and getters do for them all
void WickedCall_SetMeshBaseColor(sMesh* pMesh, int r, int g, int b)
{
	if (!pMesh) return;
	pMesh->mMaterial.Diffuse.r = r / 255.0f;
	pMesh->mMaterial.Diffuse.g = g / 255.0f;
	pMesh->mMaterial.Diffuse.b = b / 255.0f;
	WickedCall_SetMeshMaterial(pMesh, true);
}

void WickedCall_GetMeshBaseColor(sMesh* pMesh, int* r, int* g, int* b)
{
	if (!pMesh) return;
	*r = pMesh->mMaterial.Diffuse.r * 255.0f;
	*g = pMesh->mMaterial.Diffuse.g * 255.0f;
	*b = pMesh->mMaterial.Diffuse.b * 255.0f;
}

void WickedCall_SetMeshEmissiveColor(sMesh* pMesh, int r, int g, int b)
{
	if (!pMesh) return;
	pMesh->mMaterial.Emissive.r = r / 255.0f;
	pMesh->mMaterial.Emissive.g = g / 255.0f;
	pMesh->mMaterial.Emissive.b = b / 255.0f;
	WickedCall_SetMeshMaterial(pMesh, false);
}

void WickedCall_GetMeshEmissiveColor(sMesh* pMesh, int* r, int* g, int* b)
{
	if (!pMesh) return;
	*r = pMesh->mMaterial.Emissive.r * 255.0f;
	*g = pMesh->mMaterial.Emissive.g * 255.0f;
	*b = pMesh->mMaterial.Emissive.b * 255.0f;
}

void WickedCall_SetObjectEmissiveColor(sObject* pObject, int r, int g, int b)
{
	for (int iMesh = 0; iMesh < pObject->iMeshCount; iMesh++)
	{
		sMesh* pMesh = pObject->ppMeshList[iMesh];
		if (pMesh)
		{
			pMesh->mMaterial.Emissive.r = r / 255.0f;
			pMesh->mMaterial.Emissive.g = g / 255.0f;
			pMesh->mMaterial.Emissive.b = b / 255.0f;
			WickedCall_SetMeshMaterial(pMesh, false);
		}
	}
}

void WickedCall_GetObjectEmissiveColor(sObject* pObject, int* r, int* g, int* b)
{
	for (int iMesh = 0; iMesh < pObject->iMeshCount; iMesh++)
	{
		sMesh* pMesh = pObject->ppMeshList[iMesh];
		if (pMesh)
		{
			*r = pMesh->mMaterial.Emissive.r * 255.0f;
			*g = pMesh->mMaterial.Emissive.g * 255.0f;
			*b = pMesh->mMaterial.Emissive.b * 255.0f;
			break;
		}
	}
}

void WickedCall_SetObjectNormalness(sObject* pObject, float normalness)
{
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		if (pObject->ppFrameList[i]->pMesh)
		{
			sMesh* pMesh = pObject->ppFrameList[i]->pMesh;
			if (pMesh)
			{
				// get wicked meshID
				wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
				if (mesh)
				{
					// get material from mesh
					uint64_t materialEntity = mesh->subsets[0].materialID;
					wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
					if (pObjectMaterial)
					{
						pObjectMaterial->SetNormalMapStrength(normalness);
					}
				}
			}
		}
	}
}
float WickedCall_GetObjectNormalness(sObject* pObject)
{
	float normalness = 1.0f;
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		if (pObject->ppFrameList[i]->pMesh)
		{
			sMesh* pMesh = pObject->ppFrameList[i]->pMesh;
			if (pMesh)
			{
				// get wicked meshID
				wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
				if (mesh)
				{
					// get material from mesh
					uint64_t materialEntity = mesh->subsets[0].materialID;
					wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
					if (pObjectMaterial)
					{
						normalness = pObjectMaterial->normalMapStrength;// GetNormalMapStrength();
						break;
					}
				}
			}
		}
	}
	return normalness;
}
void WickedCall_SetObjectRoughness(sObject* pObject, float roughness)
{
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		if (pObject->ppFrameList[i]->pMesh)
		{
			sMesh* pMesh = pObject->ppFrameList[i]->pMesh;
			if (pMesh)
			{
				wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
				if (mesh)
				{
					uint64_t materialEntity = mesh->subsets[0].materialID;
					wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
					if (pObjectMaterial)
					{
						pObjectMaterial->SetRoughness(roughness);
					}
				}
			}
		}
	}
}
float WickedCall_GetObjectRoughness(sObject* pObject)
{
	float roughness = 0.0f;
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		if (pObject->ppFrameList[i]->pMesh)
		{
			sMesh* pMesh = pObject->ppFrameList[i]->pMesh;
			if (pMesh)
			{
				wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
				if (mesh)
				{
					uint64_t materialEntity = mesh->subsets[0].materialID;
					wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
					if (pObjectMaterial)
					{
						roughness = pObjectMaterial->roughness;// ->GetRoughness();
						break;
					}
				}
			}
		}
	}
	return roughness;
}
void WickedCall_SetObjectMetalness(sObject* pObject, float metalness)
{
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		if (pObject->ppFrameList[i]->pMesh)
		{
			sMesh* pMesh = pObject->ppFrameList[i]->pMesh;
			if (pMesh)
			{
				wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
				if (mesh)
				{
					uint64_t materialEntity = mesh->subsets[0].materialID;
					wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
					if (pObjectMaterial)
					{
						pObjectMaterial->SetMetalness(metalness);
					}
				}
			}
		}
	}
}
float WickedCall_GetObjectMetalness(sObject* pObject)
{
	float metalness = 0.0f;
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		if (pObject->ppFrameList[i]->pMesh)
		{
			sMesh* pMesh = pObject->ppFrameList[i]->pMesh;
			if (pMesh)
			{
				wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
				if (mesh)
				{
					uint64_t materialEntity = mesh->subsets[0].materialID;
					wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
					if (pObjectMaterial)
					{
						metalness = pObjectMaterial->metalness;// GetMetalness();
					}
				}
			}
		}
	}
	return metalness;
}

void WickedCall_SetObjectEmissiveStrength(sObject* pObject, float strength)
{
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		if (pObject->ppFrameList[i]->pMesh)
		{
			sMesh* pMesh = pObject->ppFrameList[i]->pMesh;
			if (pMesh)
			{
				wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
				if (mesh)
				{
					uint64_t materialEntity = mesh->subsets[0].materialID;
					wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
					if (pObjectMaterial)
					{
						pObjectMaterial->SetEmissiveStrength(strength);
					}
				}
			}
		}
	}
}

float WickedCall_GetObjectEmissiveStrength(sObject* pObject)
{
	float strength = 0.0f;
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		if (pObject->ppFrameList[i]->pMesh)
		{
			sMesh* pMesh = pObject->ppFrameList[i]->pMesh;
			if (pMesh)
			{
				wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
				if (mesh)
				{
					uint64_t materialEntity = mesh->subsets[0].materialID;
					wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
					if (pObjectMaterial)
					{
						strength = pObjectMaterial->GetEmissiveStrength();
						break;
					}
				}
			}
		}
	}
	return strength;
}

void WickedCall_TextureObject(sObject* pObject,sMesh* pJustThisMesh)
{
	for (int iMeshIndex = 0; iMeshIndex < pObject->iMeshCount; iMeshIndex++)
	{
		sMesh* pMesh = pObject->ppMeshList[iMeshIndex];
		if (pMesh)
		{
			if (pJustThisMesh == NULL || (pJustThisMesh == pMesh)) 
			{
				WickedSetMeshNumber(iMeshIndex);
				WickedCall_TextureMesh(pMesh);
			}
		}
	}
}

void WickedCall_TextureMeshWithImagePtr(sMesh* pMesh, int iPutInEmissivemode)
{
	//PE: This system can only be used for prompt and other FORMAT_R8G8B8A8_UNORM textures.
	//PE: If you try it with anything else it will crash.
	if (pMesh)
	{
		// get wicked meshID
		wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
		if (mesh)
		{
			// get material from mesh
			uint64_t materialEntity = mesh->subsets[0].materialID;
			wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
			if (pObjectMaterial && pMesh->pTextures)
			{
				// get old DX11 image ptr
				sTexture* pMeshTexture = &pMesh->pTextures[0];
				if (pMeshTexture)
				{
					ID3D11Resource* pTexturePtr = pMeshTexture->pTexturesRef;
					if (pTexturePtr)
					{
						// set default material values
						pObjectMaterial->baseColor = XMFLOAT4(1, 1, 1, 1);
						pObjectMaterial->roughness = 0;
						pObjectMaterial->metalness = 0;
						pObjectMaterial->reflectance = 0.04f;// 0.002f;

						// first delete old textures
						if (pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].resource)
						{
							pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].resource = nullptr;
							pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name = "";
							pObjectMaterial->SetDirty();
							wiJobSystem::context ctx;
							wiJobSystem::Wait(ctx);
						}
						if (pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource)
						{
							pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource = nullptr;
							pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = "";
							pObjectMaterial->SetDirty();
							wiJobSystem::context ctx;
							wiJobSystem::Wait(ctx);
						}

						// set texture resource description
						TextureDesc desc;
						desc.BindFlags = BIND_SHADER_RESOURCE;
						desc.CPUAccessFlags = 0;
						desc.Width = ImageWidth(pMeshTexture->iImageID);
						desc.Height = ImageHeight(pMeshTexture->iImageID);
						desc.Depth = 32;
						desc.MipLevels = 1;
						desc.ArraySize = 1;
						desc.MiscFlags = 0;
						desc.Usage = USAGE_IMMUTABLE;
						desc.Format = FORMAT_R8G8B8A8_UNORM;
						desc.type = TextureDesc::TEXTURE_2D;

						// get initdata ready
						std::vector<SubresourceData> InitData;

						// get access to dx11 texture desc
						DWORD bitdepth = 4;
						LPGGSURFACE pTextureInterface = NULL;
						pTexturePtr->QueryInterface<ID3D11Texture2D>(&pTextureInterface);
						D3D11_TEXTURE2D_DESC dx11desc;
						pTextureInterface->GetDesc(&dx11desc);

						// create system memory version
						ID3D11Texture2D* pTempSysMemTexture = NULL;
						D3D11_TEXTURE2D_DESC StagedDesc = { dx11desc.Width, dx11desc.Height, 1, 1, dx11desc.Format, 1, 0, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0 };
						m_pD3D->CreateTexture2D( &StagedDesc, NULL, &pTempSysMemTexture );
						if (pTempSysMemTexture)
						{
							// and copy texture image to it
							D3D11_BOX rc = { 0, 0, 0, (LONG)dx11desc.Width, (LONG)dx11desc.Height, 1 };
							m_pImmediateContext->CopySubresourceRegion(pTempSysMemTexture, 0, 0, 0, 0, pTextureInterface, 0, &rc);

							// lock for reading staging texture
							GGLOCKED_RECT d3dlock;
							if (SUCCEEDED(m_pImmediateContext->Map(pTempSysMemTexture, 0, D3D11_MAP_READ, 0, &d3dlock)))
							{
								// work out size of all data for this texture
								int iSizeOfBitmapData = dx11desc.Width*dx11desc.Height*bitdepth;

								// copy dx11 system staged texture data into initdata
								SubresourceData subresourceData;
								LPSTR pTextureMem = new char[iSizeOfBitmapData];
								memset(pTextureMem, 0, iSizeOfBitmapData);
								subresourceData.pSysMem = pTextureMem;
								subresourceData.SysMemPitch = dx11desc.Width * 4;
								subresourceData.SysMemSlicePitch = iSizeOfBitmapData * 4;
								InitData.push_back(subresourceData);

								// copy from surface to newly created texture mem data
								LPSTR pSrc = (LPSTR)d3dlock.pData;
								LPSTR pPtr = pTextureMem;
								DWORD dwDataWidth = dx11desc.Width*bitdepth;
								for (DWORD y = 0; y < dx11desc.Height; y++)
								{
									//PE: Get a crash here on BC3 textures. , Also got a crash on a BC1 using 12 mip levels ? (source read access)
									memcpy(pPtr, pSrc, dwDataWidth);
									pPtr += dwDataWidth;
									pSrc += d3dlock.RowPitch;
								}
								m_pImmediateContext->Unmap(pTempSysMemTexture, 0);
							}

							// free temp system surface
							SAFE_RELEASE(pTempSysMemTexture);
						}

						// release interface to original texture
						SAFE_RELEASE ( pTextureInterface );

						// give new texture a name (tests if we are freeing these registered resources)

						// PREBEN, it would seem this random name thing proves that the old named and registered images need deleting or we !!MEMORY LEAK!!
						// and also it retrieves the first image with the used name, so new images created with the same name are ignored.
						// needs closer looking at this one (used by CCP, EBE and LUA Prompt to create unique textures)

						char pMassivelyRandomTexName[MAX_PATH];
						sprintf(pMassivelyRandomTexName, "TotallyRandom%d", (int)(rand() % 99999));
						std::string sTextureName = pMassivelyRandomTexName;// "OldImagePtrTexture";
						//WickedCall_DeleteImage(sTextureName);	// leelee, this ensures only ONE copy of this created texture exists, but the engine
																// will likely require many uniquely created, so need more unique names instead of this hack!

						int found = 0;
						std::shared_ptr<wiResource> resource = wiResourceManager::GetResource( sTextureName, 1, &found );

						if ( !found )
						{
							// use desc and initdata to create the texture
							wiRenderer::GetDevice()->CreateTexture(&desc, InitData.data(), &resource->texture);
							wiRenderer::GetDevice()->SetName(&resource->texture, sTextureName.c_str());
						}

						// create a new resource manually
						pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].name = sTextureName;
						pObjectMaterial->textures[MaterialComponent::BASECOLORMAP].resource = resource;
						if (iPutInEmissivemode == 1)
						{
							// create second emissive texture so it is lit same from any angle, and reduce baseColor influence (except its alpha mask)
							sprintf(pMassivelyRandomTexName, "TotallyRandom%d", (int)(rand() % 99999));
							sTextureName = pMassivelyRandomTexName;// "OldImagePtrTextureEmssive";

							std::shared_ptr<wiResource> resource2 = wiResourceManager::GetResource( sTextureName, 1, &found );

							if ( !found )
							{
								wiRenderer::GetDevice()->CreateTexture(&desc, InitData.data(), &resource2->texture);
								wiRenderer::GetDevice()->SetName(&resource2->texture, sTextureName.c_str());
							}

							pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].name = sTextureName;
							pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource = resource2;
							//WickedCall_AddImageToList(pObjectMaterial->textures[MaterialComponent::EMISSIVEMAP].resource, IMAGERES_LEVEL, sTextureName);
							pObjectMaterial->SetEmissiveStrength(20.0f);
							pObjectMaterial->baseColor = XMFLOAT4(0, 0, 0, 1);
						}

						// inform engine of texture change here
						pObjectMaterial->SetDirty();
					}
				}
			}
		}
	}
}

void WickedCall_TextureObjectWithImagePtr(sObject* pObject, int iPutInEmissivemode)
{
	for (int iMeshIndex = 0; iMeshIndex < pObject->iMeshCount; iMeshIndex++)
	{
		sMesh* pMesh = pObject->ppMeshList[iMeshIndex];
		if (pMesh)
		{
			WickedSetMeshNumber(iMeshIndex);
			WickedCall_TextureMeshWithImagePtr(pMesh,iPutInEmissivemode);
		}
	}
}

// GG: where the renderer draws an object: its root transform's world position (harness DRAWN_POS); false with no root
bool WickedCall_DrawnPosition(sObject* pObject, float* pXYZ)
{
	if (pObject == NULL || pObject->wickedrootentityindex == 0) return false;
	wiScene::TransformComponent* pTransform = wiScene::GetScene().transforms.GetComponent(pObject->wickedrootentityindex);
	if (pTransform == NULL) return false;
	XMFLOAT3 pos = pTransform->GetPosition();
	pXYZ[0] = pos.x; pXYZ[1] = pos.y; pXYZ[2] = pos.z;
	return true;
}

void WickedCall_UpdateObject(sObject* pObject)
{
	// called when pos, rot or scale updated
	uint64_t rootEntity = pObject->wickedrootentityindex;
	if ( rootEntity > 0 )
	{
		// set a transform for the object
		wiScene::TransformComponent* pTransform = wiScene::GetScene().transforms.GetComponent(rootEntity);
		if (pObject->position.bCustomWorldMatrix == false)
		{
			// start with fres transform
			pTransform->ClearTransform();

			// work out offsets of object before applying world position/rot/etc
			sFrame* pFrame = pObject->pFrame;
			if (pFrame)
			{
				// using first frame orientation to control an object wide adjustment (from importer (or from DBO))
				// rotation
				XMFLOAT3 rotinrads;
				rotinrads.x = GGToRadian(pFrame->vecRotation.x);
				rotinrads.y = GGToRadian(pFrame->vecRotation.y);
				rotinrads.z = GGToRadian(pFrame->vecRotation.z);
				XMMATRIX rot;
				rot = XMMatrixRotationX(rotinrads.x);
				rot = rot * XMMatrixRotationY(rotinrads.y);
				rot = rot * XMMatrixRotationZ(rotinrads.z);
				XMVECTOR S;
				XMVECTOR R;
				XMVECTOR T;
				XMMatrixDecompose(&S, &R, &T, rot);
				pTransform->Rotate(R);

				// work out MAX rotation matrix
				GGMATRIX matRotation;
				GGMATRIX matRotateX, matRotateY, matRotateZ;
				GGMatrixRotationX(&matRotateX, GGToRadian(pFrame->vecRotation.x));	// x rotation
				GGMatrixRotationY(&matRotateY, GGToRadian(pFrame->vecRotation.y));	// y rotation
				GGMatrixRotationZ(&matRotateZ, GGToRadian(pFrame->vecRotation.z));	// z rotation
				matRotation = matRotateX * matRotateY * matRotateZ;

				// translation (using above rotation on the offset)
				GGVECTOR3 vecPosOffset = GGVECTOR3(pFrame->vecOffset.x, pFrame->vecOffset.y, pFrame->vecOffset.z);
				GGVec3TransformCoord(&vecPosOffset, &vecPosOffset, &matRotation);
				XMFLOAT3 applyPosOffset = { 0,0,0 };
				applyPosOffset.x = vecPosOffset.x;
				applyPosOffset.y = vecPosOffset.y;
				applyPosOffset.z = vecPosOffset.z;
				pTransform->Translate(applyPosOffset);
			}
			// apply world
			pTransform->Translate(XMFLOAT3(pObject->position.vecPosition.x, pObject->position.vecPosition.y, pObject->position.vecPosition.z));
			if (pObject->bUseFixedSize)
				pTransform->Scale(XMFLOAT3(pObject->vecFixedSize.x, pObject->vecFixedSize.y, pObject->vecFixedSize.z));
			else
				pTransform->Scale(XMFLOAT3(pObject->position.vecScale.x, pObject->position.vecScale.y, pObject->position.vecScale.z));

			XMFLOAT3 rotationinrads;
			rotationinrads.x = GGToRadian(pObject->position.vecRotate.x);
			rotationinrads.y = GGToRadian(pObject->position.vecRotate.y);
			rotationinrads.z = GGToRadian(pObject->position.vecRotate.z);
			#ifndef MATCHCLASSICROTATION
			pTransform->RotateRollPitchYaw(rotationinrads);
			#else
			//PE: This will match how classic rotation work.
			XMMATRIX rot;
			rot = XMMatrixRotationX(rotationinrads.x);
			rot = rot * XMMatrixRotationY(rotationinrads.y);
			rot = rot * XMMatrixRotationZ(rotationinrads.z);
			XMVECTOR S;
			XMVECTOR R;
			XMVECTOR T;
			XMMatrixDecompose(&S, &R, &T, rot);
			pTransform->Rotate(R);
			#endif
			if (pObject->position.bApplyPivot == true)
			{
				GGMATRIX matPivot = pObject->position.matPivot;
				XMFLOAT4X4 pivotmatrix;
				pivotmatrix._11 = matPivot._11;
				pivotmatrix._12 = matPivot._12;
				pivotmatrix._13 = matPivot._13;
				pivotmatrix._14 = matPivot._14;
				pivotmatrix._21 = matPivot._21;
				pivotmatrix._22 = matPivot._22;
				pivotmatrix._23 = matPivot._23;
				pivotmatrix._24 = matPivot._24;
				pivotmatrix._31 = matPivot._31;
				pivotmatrix._32 = matPivot._32;
				pivotmatrix._33 = matPivot._33;
				pivotmatrix._34 = matPivot._34;
				pivotmatrix._41 = matPivot._41;
				pivotmatrix._42 = matPivot._42;
				pivotmatrix._43 = matPivot._43;
				pivotmatrix._44 = matPivot._44;
				XMVECTOR S, R, T;
				XMMatrixDecompose(&S, &R, &T, XMLoadFloat4x4(&pivotmatrix));
				XMFLOAT4 rotation_local;
				XMStoreFloat4(&rotation_local, R);
				pTransform->Rotate(rotation_local);
			}
		}
		else
		{
			GGMATRIX worldmatrix = pObject->position.matWorld;
			pTransform->world._11 = worldmatrix._11;
			pTransform->world._12 = worldmatrix._12;
			pTransform->world._13 = worldmatrix._13;
			pTransform->world._14 = worldmatrix._14;
			pTransform->world._21 = worldmatrix._21;
			pTransform->world._22 = worldmatrix._22;
			pTransform->world._23 = worldmatrix._23;
			pTransform->world._24 = worldmatrix._24;
			pTransform->world._31 = worldmatrix._31;
			pTransform->world._32 = worldmatrix._32;
			pTransform->world._33 = worldmatrix._33;
			pTransform->world._34 = worldmatrix._34;
			pTransform->world._41 = worldmatrix._41;
			pTransform->world._42 = worldmatrix._42;
			pTransform->world._43 = worldmatrix._43;
			pTransform->world._44 = worldmatrix._44;
			pTransform->ApplyTransform();
		}
		pTransform->UpdateTransform();
		pTransform->SetDirty();
	}
}

void WickedCall_UpdateLimbsOfObject(sObject* pObject)
{
	// called when we 'know' that we have moved limbs/frame within the object and need wicked to reflect this
	for (int iF = 0; iF < pObject->iFrameCount; iF++)
	{
		sFrame* pFrame = pObject->ppFrameList[iF];
		if (pFrame)
		{
			Entity framewickedentity = pFrame->wickedobjindex;
			TransformComponent* pTransform = wiScene::GetScene().transforms.GetComponent(framewickedentity);
			if (pTransform)
			{
				pTransform->ClearTransform();
				pTransform->Translate(XMFLOAT3(pFrame->vecOffset.x, pFrame->vecOffset.y, pFrame->vecOffset.z));
				pTransform->Scale(XMFLOAT3(pFrame->vecScale.x, pFrame->vecScale.y, pFrame->vecScale.z));
				XMFLOAT3 rotationinrads;
				rotationinrads.x = GGToRadian(pFrame->vecRotation.x);
				rotationinrads.y = GGToRadian(pFrame->vecRotation.y);
				rotationinrads.z = GGToRadian(pFrame->vecRotation.z);
				pTransform->RotateRollPitchYaw(rotationinrads);
				pTransform->UpdateTransform();
				pTransform->SetDirty();
			}
		}
	}
}

// one limb moved from Lua (RotateLimb / OffsetLimb write the frame's user matrix): give its Wicked transform the local
// matrix the DBO renderer used, the user matrix times the frame's original matrix from the model file
// (WickedCall_UpdateLimbsOfObject rebuilds from the user values alone, which suits Environment Builder objects only)
void WickedCall_UpdateLimbFromFrame(sObject* pObject, int iLimb)
{
	if (!pObject || !pObject->ppFrameList || iLimb < 0 || iLimb >= pObject->iFrameCount) return;
	sFrame* pFrame = pObject->ppFrameList[iLimb];
	if (!pFrame) return;

	// a mesh skinned to an armature keeps an identity transform under it (WickedCall_LoadNode); its bones move instead,
	// so say once for each limb which bone to turn (Lua's GetEntityLimbBone gives its limb number)
	if (pFrame->pMesh && pFrame->pMesh->dwBoneCount > 0)
	{
		static std::unordered_map<uint64_t, bool> skinnedLimbReported;
		uint64_t key = ((uint64_t)pObject->dwObjectNumber << 32) | (uint32_t)iLimb;
		if (skinnedLimbReported.find(key) == skinnedLimbReported.end())
		{
			skinnedLimbReported[key] = true;
			char pMsg[512];
			sprintf(pMsg, "Limb %d (%s) of object %d is skinned to %d bone(s), the first %s: a limb rotation, offset or pivot moves the bone's limb, not this one",
				iLimb, pFrame->szName, (int)pObject->dwObjectNumber, (int)pFrame->pMesh->dwBoneCount, pFrame->pMesh->pBones ? pFrame->pMesh->pBones[0].szName : "?");
			void timestampactivity(int i, char* desc_s);
			timestampactivity(0, pMsg);
		}
		return;
	}

	TransformComponent* pTransform = wiScene::GetScene().transforms.GetComponent(pFrame->wickedobjindex);
	if (!pTransform) return;

	GGMATRIX matLocal = pFrame->matUserMatrix * pFrame->matOriginal;
	pTransform->world._11 = matLocal._11; pTransform->world._12 = matLocal._12; pTransform->world._13 = matLocal._13; pTransform->world._14 = matLocal._14;
	pTransform->world._21 = matLocal._21; pTransform->world._22 = matLocal._22; pTransform->world._23 = matLocal._23; pTransform->world._24 = matLocal._24;
	pTransform->world._31 = matLocal._31; pTransform->world._32 = matLocal._32; pTransform->world._33 = matLocal._33; pTransform->world._34 = matLocal._34;
	pTransform->world._41 = matLocal._41; pTransform->world._42 = matLocal._42; pTransform->world._43 = matLocal._43; pTransform->world._44 = matLocal._44;
	pTransform->ApplyTransform();
	pTransform->UpdateTransform();
	pTransform->SetDirty();
}

void WickedCall_UpdateSceneForPick(void)
{
	// when position/rot/etc an object, and then need to instantly
	// cast a ray to pick, need to update scene
	//PE: Only transform update needed.
	wiScene::GetScene().UpdateSceneTransform(0);
}

void WickedCall_SetRenderOrderBias(sMesh* pMesh, float fDistanceToAdd)
{
	sFrame* pFrame = pMesh->pFrameAttachedTo;
	if (pFrame)
	{
		ObjectComponent* object = wiScene::GetScene().objects.GetComponent(pFrame->wickedobjindex);
		if (object)
		{
			object->SetRenderOrderBiasDistance(fDistanceToAdd);
		}
	}
}

float WickedCall_GetRenderOrderBias(sMesh* pMesh)
{
	sFrame* pFrame = pMesh->pFrameAttachedTo;
	if (pFrame)
	{
		ObjectComponent* object = wiScene::GetScene().objects.GetComponent(pFrame->wickedobjindex);
		if (object)
		{
			return object->GetRenderOrderBiasDistance();
		}
	}
	return 0; // compiler complains if this is missing, what's a suitable default value?
}

void WickedCall_SetLimbVisible(sFrame* pFrame, bool bVisible)
{
	if (pFrame)
	{
		ObjectComponent* object = wiScene::GetScene().objects.GetComponent(pFrame->wickedobjindex);
		if (object)
		{
			object->SetRenderable(bVisible);
		}
		//PE: Hide the mesh , or it will have no effect.
		sMesh* pMesh = pFrame->pMesh;
		if (pMesh)
		{
			wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
			if (mesh)
			{
				mesh->SetRenderable(bVisible);
			}
		}
	}
}

void WickedCall_SetObjectPreventAnyApparentOcclusion (sObject* pObject, bool bPreventAnyApparentOcclusion)
{
	for (int iF = 0; iF < pObject->iFrameCount; iF++)
	{
		sFrame* pFrame = pObject->ppFrameList[iF];
		if(pFrame)
		{
			if (pFrame->wickedobjindex > 0)
			{
				ObjectComponent* object = wiScene::GetScene().objects.GetComponent(pFrame->wickedobjindex);
				if (object)
				{
					object->SetRenderPreventAnyKindOfCulling(bPreventAnyApparentOcclusion);
				}
			}
		}
	}
}

void WickedCall_SetDisableCollision(sObject* pObject,bool collision)
{
	for (int iF = 0; iF < pObject->iFrameCount; iF++)
	{
		sFrame* pFrame = pObject->ppFrameList[iF];
		if (pFrame)
		{
			if (pFrame->wickedobjindex > 0)
			{
				ObjectComponent* object = wiScene::GetScene().objects.GetComponent(pFrame->wickedobjindex);
				if (object)
				{
					object->SetDisableCollision(collision);
				}
			}
		}
	}
}

void WickedCall_SetObjectVisible ( sObject* pObject, bool bVisible )
{
	for (int iF = 0; iF < pObject->iFrameCount; iF++)
	{
		bool bVisForThisFrame = bVisible;
		sFrame* pFrame = pObject->ppFrameList[iF];
		if (pFrame->pMesh && pFrame->pMesh->bVisible == false ) bVisForThisFrame = false; // if limb was hiddem keep hidden until otherwise
		WickedCall_SetLimbVisible(pFrame, bVisForThisFrame);
	}
}

void WickedCall_GlueObjectToObject(sObject* pObjectToGlue, sObject* pParentObject, int iLimb, int iObjIDToSyncAnimTo, int iWorldToLocal)
{
	// attaches this entity object to a parent entity object
	if ( pObjectToGlue && pParentObject )
	{
		uint64_t rootToGlueEntity = pObjectToGlue->wickedrootentityindex;
		if (rootToGlueEntity > 0)
		{
			if (iLimb < pParentObject->iFrameCount)
			{
				sFrame* pFrame = pParentObject->ppFrameList[iLimb];
				uint64_t objectParentToAttachTo = pFrame->wickedobjindex;
				if (rootToGlueEntity > 0)
				{
					// attach child to parent
					bool bAlreadyInChildPosition = false; // i.e. offset to this parent, not world position
					if (iWorldToLocal == 1) bAlreadyInChildPosition = true;
					wiScene::GetScene().Component_Attach(rootToGlueEntity, objectParentToAttachTo, bAlreadyInChildPosition);

					// additionally assign child an ability to perfectly sync anim with parent
					if (pObjectToGlue->pAnimationSet)
					{
						// first animset only for frame return
						sAnimationSet* pAnimSet = pObjectToGlue->pAnimationSet;
						if (pAnimSet)
						{
							Entity animentity = pAnimSet->wickedanimentityindex;
							AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(animentity);
							if (animationcomponent)
							{
								if (iObjIDToSyncAnimTo != -1)
								{
									// find the animation component of the parent to assign to this child animation 
									sObject* GetObjectData(int iID);
									sObject* pParentObjWithAnim = GetObjectData(iObjIDToSyncAnimTo);
									if (pParentObjWithAnim->pAnimationSet)
									{
										// first animset only for frame return
										sAnimationSet* pParentAnimSet = pParentObjWithAnim->pAnimationSet;
										if (pParentAnimSet)
										{
											Entity parentanimentity = pParentAnimSet->wickedanimentityindex;
											AnimationComponent* parentanimationcomponent = wiScene::GetScene().animations.GetComponent(animentity);
											if (parentanimationcomponent)
											{
												parentanimationcomponent->UsePrimaryAnimTimer(0, parentanimentity);
												animationcomponent->UsePrimaryAnimTimer(parentanimentity, 0);
											}
										}
									}
								}
								else
								{
									// unsync child from parent (probably not used in favor of unglue/glue operation as one presently used)
									animationcomponent->UsePrimaryAnimTimer(0,0);
								}
							}
						}
					}
				}
			}
		}
	}
}

void WickedCall_UnGlueObjectToObject(sObject* pObjectToUnGlue)
{
	// deattaches entity object from any parent
	if ( pObjectToUnGlue )
	{
		uint64_t rootToUnGlueEntity = pObjectToUnGlue->wickedrootentityindex;
		if (rootToUnGlueEntity > 0)
		{
			wiScene::GetScene().Component_Detach(rootToUnGlueEntity);
			if (pObjectToUnGlue->pAnimationSet)
			{
				sAnimationSet* pAnimSet = pObjectToUnGlue->pAnimationSet;
				if (pAnimSet)
				{
					Entity animentity = pAnimSet->wickedanimentityindex;
					AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(animentity);
					if (animationcomponent)
					{
						animationcomponent->UsePrimaryAnimTimer(0,0);
					}
				}
			}
		}
	}
}

void WickedCall_PresetObjectRenderLayer(int iLayerMask)
{
	g_iWickedLayerMaskPreference = iLayerMask;
	g_iWickedLayerMaskOptionalLimb = -1;
}

void WickedCall_PresetObjectLimbRenderLayer(int iLayerMask, int iLimb)
{
	g_iWickedLayerMaskPreference = iLayerMask;
	g_iWickedLayerMaskOptionalLimb = iLimb;
}

void WickedCall_PresetObjectUVScale(float fUScale, float fVScale)
{
	g_iWickedUScalePreference = fUScale;
	g_iWickedVScalePreference = fVScale;
}

void WickedCall_PresetObjectCreateOnDemand(bool bCreateOnlyWhenUsed)
{
	// for some objects, like explosion planes, we have avoided creating
	// a wicked object for it to save on engine management, and will accept
	// the small hit of the objects creation until we entirely replace
	// all decal/particle systems with a GPU particle system
	g_bWickedCreateOnlyWhenUsed = bCreateOnlyWhenUsed;
}

void WickedCall_PresetObjectIgnoreTextures(bool bIgnoreTextureInfo)
{
	// used when we know DBOs have textures but we do not want to try and load any
	// such as the widget DBO objects which carry some rogue old material names
	g_bWickedIgnoreTextureInfo = bIgnoreTextureInfo;
}

void WickedCall_PresetObjectTextureFromImagePtr(bool bUseImagePtrInsteadOfTexFile, int iPutInEmissiveMode)
{
	// use this flag when you want to force a TextureObject function to use the ImagePtr to source the texture
	// rather than the texture filename stored in the texture structure of the mesh (the default behavior)
	g_bWickedUseImagePtrInsteadOfTexFile = bUseImagePtrInsteadOfTexFile;
	g_iWickedPutInEmissiveMode = iPutInEmissiveMode;
}

void WickedCall_PresetObjectPutInEmissive(int iPutInEmissiveMode)
{
	g_iWickedPutInEmissiveMode = iPutInEmissiveMode;
}

void WickedCall_RotateLimb(sObject* pObject, sFrame* pFrame, float fAX, float fAY, float fAZ)
{
	if (pFrame->pAnimRef)
	{
		if (pObject->pAnimationSet)
		{
			uint64_t wickedanimationindex = pObject->pAnimationSet->wickedanimentityindex;
			AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(wickedanimationindex);
			if (animationcomponent)
			{
				int iIndex = pFrame->pAnimRef->wickedanimationchannel[1];
				if (iIndex >= 0)//&& iIndex < animationcomponent->channels.size())
				{
					AnimationComponent::AnimationChannel* pAnimationChannel = &animationcomponent->channels[iIndex];
					if (pAnimationChannel)
					{
						pAnimationChannel->iUsePreFrame = 1;
						pAnimationChannel->qPreFrameRotation = XMQuaternionRotationRollPitchYaw(GGToRadian(fAX), GGToRadian(fAY), GGToRadian(fAZ));
					}
				}
			}
		}
	}
}

void WickedCall_CalculateWorldQuat(GGVECTOR4* pQuatA, GGVECTOR4* pQuatB, GGVECTOR4* pQuatResult)
{
	XMVECTOR qQuatA = XMLoadFloat4(&XMFLOAT4(pQuatA->x, pQuatA->y, pQuatA->z, pQuatA->w));
	XMVECTOR qQuatB = XMLoadFloat4(&XMFLOAT4(pQuatB->x, pQuatB->y, pQuatB->z, pQuatB->w));
	XMVECTOR qResult = XMQuaternionMultiply(qQuatA, qQuatB);
	pQuatResult->x = qResult.m128_f32[0];
	pQuatResult->y = qResult.m128_f32[1];
	pQuatResult->z = qResult.m128_f32[2];
	pQuatResult->w = qResult.m128_f32[3];
}

void WickedCall_CalculateQuatDiff(GGVECTOR4* pQuatA, GGVECTOR4* pQuatB, GGVECTOR4* pQuatDiff)
{
	XMVECTOR qQuatA = XMLoadFloat4(&XMFLOAT4(pQuatA->x, pQuatA->y, pQuatA->z, pQuatA->w));
	XMVECTOR qQuatB = XMLoadFloat4(&XMFLOAT4(pQuatB->x, pQuatB->y, pQuatB->z, pQuatB->w));
	qQuatA = XMQuaternionInverse(qQuatA);
	XMVECTOR qRotationDiff = XMQuaternionMultiply(qQuatA, qQuatB);
	pQuatDiff->x = qRotationDiff.m128_f32[0];
	pQuatDiff->y = qRotationDiff.m128_f32[1];
	pQuatDiff->z = qRotationDiff.m128_f32[2];
	pQuatDiff->w = qRotationDiff.m128_f32[3];
}

void WickedCall_CalculateQuatFromCombined(sObject* pObject, sFrame* pFrame, GGVECTOR4* pQuat)
{
	GGMATRIX matCombined = pFrame->matCombined;
	XMFLOAT4X4 matLimbRot;
	matLimbRot._11 = matCombined._11;
	matLimbRot._12 = matCombined._12;
	matLimbRot._13 = matCombined._13;
	matLimbRot._14 = matCombined._14;
	matLimbRot._21 = matCombined._21;
	matLimbRot._22 = matCombined._22;
	matLimbRot._23 = matCombined._23;
	matLimbRot._24 = matCombined._24;
	matLimbRot._31 = matCombined._31;
	matLimbRot._32 = matCombined._32;
	matLimbRot._33 = matCombined._33;
	matLimbRot._34 = matCombined._34;
	matLimbRot._41 = 0;
	matLimbRot._42 = 0;
	matLimbRot._43 = 0;
	matLimbRot._44 = 0;
	XMMATRIX finalMat = XMLoadFloat4x4(&matLimbRot);
	XMVECTOR qRotation = XMQuaternionRotationMatrix(finalMat);
	pQuat->x = qRotation.m128_f32[0];
	pQuat->y = qRotation.m128_f32[1];
	pQuat->z = qRotation.m128_f32[2];
	pQuat->w = qRotation.m128_f32[3];
}

void WickedCall_OverrideLimbWithCombined(sObject* pObject, sFrame* pFrame, bool bIncludeTranslation)
{
	if (pFrame->pAnimRef)
	{
		if (pObject->pAnimationSet)
		{
			uint64_t wickedanimationindex = pObject->pAnimationSet->wickedanimentityindex;
			AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(wickedanimationindex);
			if (animationcomponent)
			{
				int iIndexPos = pFrame->pAnimRef->wickedanimationchannel[0];
				int iIndexRot = pFrame->pAnimRef->wickedanimationchannel[1];
				if (iIndexPos >= 0)//&& iIndexPos < animationcomponent->channels.size() && iIndexRot >= 0 && iIndexRot < animationcomponent->channels.size())
				{
					AnimationComponent::AnimationChannel* pAnimationChannelPos = &animationcomponent->channels[iIndexPos];
					AnimationComponent::AnimationChannel* pAnimationChannelRot = &animationcomponent->channels[iIndexRot];
					if (pAnimationChannelPos && pAnimationChannelRot)
					{
						// translation
						pAnimationChannelPos->iUsePreFrame = 2;
						pAnimationChannelPos->vPreFrameTranslation = XMVectorSet(pFrame->matCombined._41, pFrame->matCombined._42, pFrame->matCombined._43, 0);

						// rotation
						GGMATRIX matCombined = pFrame->matCombined;
						XMFLOAT4X4 matLimbRot;
						matLimbRot._11 = matCombined._11;
						matLimbRot._12 = matCombined._12;
						matLimbRot._13 = matCombined._13;
						matLimbRot._14 = matCombined._14;
						matLimbRot._21 = matCombined._21;
						matLimbRot._22 = matCombined._22;
						matLimbRot._23 = matCombined._23;
						matLimbRot._24 = matCombined._24;
						matLimbRot._31 = matCombined._31;
						matLimbRot._32 = matCombined._32;
						matLimbRot._33 = matCombined._33;
						matLimbRot._34 = matCombined._34;
						matLimbRot._41 = 0;
						matLimbRot._42 = 0;
						matLimbRot._43 = 0;
						matLimbRot._44 = 0;
						XMMATRIX finalMat = XMLoadFloat4x4(&matLimbRot);
						XMVECTOR currentRot = XMQuaternionRotationMatrix(finalMat);
						pAnimationChannelRot->iUsePreFrame = 2;
						pAnimationChannelRot->qPreFrameRotation = currentRot;
					}
				}
			}
		}
	}
}

void WickedCall_OverrideLimbOff(sObject* pObject, sFrame* pFrame)
{
	if (pFrame->pAnimRef)
	{
		if (pObject->pAnimationSet)
		{
			uint64_t wickedanimationindex = pObject->pAnimationSet->wickedanimentityindex;
			AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(wickedanimationindex);
			if (animationcomponent)
			{
				int iIndexPos = pFrame->pAnimRef->wickedanimationchannel[0];
				int iIndexRot = pFrame->pAnimRef->wickedanimationchannel[1];
				if (iIndexPos >= 0)//&& iIndexPos < animationcomponent->channels.size() && iIndexRot >= 0 && iIndexRot < animationcomponent->channels.size())
				{
					AnimationComponent::AnimationChannel* pAnimationChannelPos = &animationcomponent->channels[iIndexPos];
					AnimationComponent::AnimationChannel* pAnimationChannelRot = &animationcomponent->channels[iIndexRot];
					if (pAnimationChannelPos) pAnimationChannelPos->iUsePreFrame = 0;
					if (pAnimationChannelRot) pAnimationChannelRot->iUsePreFrame = 0;
				}
			}
		}
	}
}

void WickedCall_SetBip01Position(sObject* pObject, sFrame* pFrame, int iUseMode, float fX, float fZ)
{
	if (pFrame->pAnimRef)
	{
		if (pObject->pAnimationSet)
		{
			uint64_t wickedanimationindex = pObject->pAnimationSet->wickedanimentityindex;
			AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(wickedanimationindex);
			if (animationcomponent)
			{
				int iIndexPos = pFrame->pAnimRef->wickedanimationchannel[0];
				if (iIndexPos >= 0)//&& iIndexPos < animationcomponent->channels.size() )
				{
					AnimationComponent::AnimationChannel* pAnimationChannel = &animationcomponent->channels[iIndexPos];
					if (pAnimationChannel)
					{
						if (iUseMode == 3)
						{
							pAnimationChannel->iUsePreFrame = 3;
							pAnimationChannel->vPreFrameTranslation = XMVectorSet(0, 0, 0, 0);
						}
						else
						{
							pAnimationChannel->iUsePreFrame = 0;
						}
					}
				}
			}
		}
	}
}

void WickedCall_SetBip01Rotation(sObject* pObject, sFrame* pFrame, int iUseMode, float fY)
{
	if (pFrame->pAnimRef)
	{
		if (pObject->pAnimationSet)
		{
			uint64_t wickedanimationindex = pObject->pAnimationSet->wickedanimentityindex;
			AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(wickedanimationindex);
			if (animationcomponent)
			{
				int iIndex = pFrame->pAnimRef->wickedanimationchannel[1];
				if (iIndex >= 0)//&& iIndex < animationcomponent->channels.size())
				{
					AnimationComponent::AnimationChannel* pAnimationChannel = &animationcomponent->channels[iIndex];
					if (pAnimationChannel)
					{
						if (iUseMode > 0)
						{
							pAnimationChannel->iUsePreFrame = iUseMode;
							pAnimationChannel->qPreFrameRotation = XMQuaternionRotationRollPitchYaw(0, 0, 0);
						}
						else
						{
							pAnimationChannel->iUsePreFrame = 0;
						}
					}
				}
			}
		}
	}
}

std::vector<sFrame*> g_pFramesToAffect;
void AddToFramesToAffect(sFrame* pFrame)
{
	if (pFrame)
	{
		g_pFramesToAffect.push_back(pFrame);
		AddToFramesToAffect(pFrame->pChild);
		AddToFramesToAffect(pFrame->pSibling);
	}
}

void WickedCall_SetObjectPreFrames(sObject* pObject, LPSTR pParentFrameName, float fFrameToUse, float fSmoothSlerpToNextShape, int iPreFrameMode)
{
	// seems a better way is to 'reuse' the animation system and specify the frame time there instead
	// of here as do not always get the exact frame due to different ways to calculate the final frame
	// so perhaps change the SRT vectors stored with keyframe and add more to wicked animation system
	fFrameToUse += 1.0f;

	// scan all frames in object, but only affect those after the parent specified (i.e. all frames after the head frame)
	sFrame* pTargetParentFrame = NULL;
	for (int iFrame = 0; iFrame < pObject->iFrameCount; iFrame++)
	{
		sFrame* pFrame = pObject->ppFrameList[iFrame];
		if (pFrame)
		{
			if (stricmp(pFrame->szName, pParentFrameName) == NULL)
			{
				pTargetParentFrame = pFrame; break;
			}
		}
	}
	if (pTargetParentFrame)
	{
		// collect all frames affected
		g_pFramesToAffect.clear();
		AddToFramesToAffect(pTargetParentFrame->pChild);

		// get animation component
		uint64_t wickedanimationindex = pObject->pAnimationSet->wickedanimentityindex;
		AnimationComponent* animationcomponent = wiScene::GetScene().animations.GetComponent(wickedanimationindex);
		if (animationcomponent)
		{
			// for each frame, copy the specified animation frame to the preframe
			for (int iF = 0; iF < g_pFramesToAffect.size(); iF++)
			{
				sFrame* pFrame = g_pFramesToAffect[iF];
				sAnimation* pAnim = pFrame->pAnimRef;
				if (pAnim)
				{
					// must loop through three channels and samplers for this frame (T then R then S)
					for (int i = 0; i < 3; i++)
					{
						// LB: new animation system in wicked wipes out "backwards_compatibility_data" so need to use
						// the new location for "keyframe_times, etc"
						// prevent crash to ensure pAnim->wickedanimationchannel[i] not -1
						if (pAnim->wickedanimationchannel[i] >= 0 && pAnim->wickedanimationsampler[i] >= 0)
						{
							// for this animation, locate the channels and samplers for the frame
							AnimationComponent::AnimationChannel* pAnimationChannel = &animationcomponent->channels[pAnim->wickedanimationchannel[i]];
							AnimationComponent::AnimationSampler* pAnimationSampler = &animationcomponent->samplers[pAnim->wickedanimationsampler[i]];
							if (pAnimationChannel && pAnimationSampler)
							{
								AnimationDataComponent* animationdata = wiScene::GetScene().animation_datas.GetComponent(pAnimationSampler->data);
								if (animationdata == nullptr)
									continue;

								// find true keyframe slot using frame time passed in (using fFrameToUse)
								int keyLeft = 0;
								int keyRight = 0;
								if (animationdata->keyframe_times.back() < fFrameToUse)
								{
									// Rightmost keyframe is already outside animation, so just snap to last keyframe:
									keyLeft = keyRight = (int)animationdata->keyframe_times.size() - 1;
								}
								else
								{
									// Search for the right keyframe (greater/equal to anim time):
									while (animationdata->keyframe_times[keyRight++] < fFrameToUse) {}
									keyRight--;
									// Left keyframe is just near right:
									keyLeft = std::max(0, keyRight - 1);
								}

								// copy the animation data as the preframe so it will be imposed on the animation 
								pAnimationChannel->fSmoothAmount = 1.0f / fSmoothSlerpToNextShape;
								if (i == 0)
								{
									pAnimationChannel->iUsePreFrame = iPreFrameMode;
									pAnimationChannel->vPreFrameTranslation = XMLoadFloat3(&((const XMFLOAT3*)animationdata->keyframe_data.data())[keyLeft]);
								}
								if (i == 1)
								{
									pAnimationChannel->iUsePreFrame = iPreFrameMode;
									pAnimationChannel->qPreFrameRotation = XMLoadFloat4(&((const XMFLOAT4*)animationdata->keyframe_data.data())[keyLeft]);
								}
								if (i == 2)
								{
									pAnimationChannel->iUsePreFrame = iPreFrameMode;
									pAnimationChannel->vPreFrameScale = XMLoadFloat3(&((const XMFLOAT3*)animationdata->keyframe_data.data())[keyLeft]);
								}
							}
						}
					}
				}
			}
		}
	}
}

void WickedCall_SetObjectRenderLayer(sObject* pObject,int iLayerMask)
{
	// only for objects that are NOT glued
	//if (pObject->position.bGlued == false && pObject->position.iBeenGluedToBy == 0)
	if ( pObject->position.iBeenGluedToBy == 0)
	{
		// this does not work, cannot seem to set the layermask AFTER you have created the object and merged it with the scene!
		for (int iF = 0; iF < pObject->iFrameCount; iF++)
		{
			uint64_t objectEntity = pObject->ppFrameList[iF]->wickedobjindex;
			if (objectEntity > 0)
			{
				wiScene::LayerComponent* pWickedLayer = wiScene::GetScene().layers.GetComponent(objectEntity);
				pWickedLayer->layerMask = iLayerMask;

				//PE: layermask is taken from the parent in the hierarchy
				HierarchyComponent* parent = wiScene::GetScene().hierarchy.GetComponent(objectEntity);
				if (parent != nullptr)
				{
					parent->layerMask_bind = iLayerMask;
				}
			}
		}
	}
}


bool Convert2Dto3D(long x , long y, float* pOutX, float* pOutY, float* pOutZ, float* pDirX, float* pDirY, float* pDirZ)
{
	//PE: Wicked Mouse is relative to windows pos. ImGui is relative to screen.
	RAY pickRay = wiRenderer::GetPickRay((long)x, (long)y, master.masterrenderer);
	*pOutX = pickRay.origin.x;
	*pOutY = pickRay.origin.y;
	*pOutZ = pickRay.origin.z;
	*pDirX = pickRay.direction.x;
	*pDirY = pickRay.direction.y;
	*pDirZ = pickRay.direction.z;
	return true;
}

float fLastTerrainHitX = 0, fLastTerrainHitY = 0, fLastTerrainHitZ = 0;

#ifdef PICKBVHTHREADED
//PE: To compare only.
bool WickedCall_GetPick2_BVH(float fMouseX, float fMouseY, float* pOutX, float* pOutY, float* pOutZ, float* pNormX, float* pNormY, float* pNormZ, uint64_t* pHitEntity, int iLayerMask)
{
	// Use wicked mouse pointer to determine intersection with solid geometry (for terrain and entity detection)
	// PE: We got hits from hidden objects like "widgets" , now ignore hidden objects in WICKEDREPO.
	bool bHitSuccess = false;

	//PE: Do not do anything if mouse is not over level editor.
	if (bImGuiGotFocus) return bHitSuccess;

	// do not wipe out hover object detection when widget plane pass happens
	if (iLayerMask & GGRENDERLAYERS_NORMAL)
	{
		g_hovered_pobject = NULL;
		g_hovered_entity = 0;
	}

	//PE: Wicked Mouse is relative to windows pos. ImGui is relative to screen.
	RAY pickRay = wiRenderer::GetPickRay((long)fMouseX, (long)fMouseY, master.masterrenderer);

	pickRay.bIgnoreNearestTriangle = true; //PE: We do not care about the closest triangle so perform early exit.

	// check scene first if flagged, then terrain which is naturally underneath
	if ((iLayerMask & GGRENDERLAYERS_NORMAL) != 0 || (iLayerMask & GGRENDERLAYERS_CURSOROBJECT) != 0 || (iLayerMask & GGRENDERLAYERS_WIDGETPLANE) != 0)
	{
		wiScene::PickResult hovered = wiScene::Pick(pickRay, RENDERTYPE_ALL, iLayerMask);
		if (hovered.entity > 0)
		{
			if ((iLayerMask & GGRENDERLAYERS_NORMAL) != 0)
			{
				sObject* pHitObject = m_ObjectManager.FindObjectFromWickedObjectEntityID(hovered.entity);
				if (pHitObject)
				{
					bool ObjectIsEntity(void* pTestObject);

					//PE: Only highlight if this is a gg entity.
					bool bIsEntity = ObjectIsEntity(pHitObject);
					if (bIsEntity)
					{
						if (iLayerMask & GGRENDERLAYERS_NORMAL)
						{
							g_hovered_pobject = pHitObject;
							g_hovered_entity = hovered.entity;
							g_hovered_dot_pobject = NULL;
							g_hovered_dot_entity = 0;
						}
					}
					else
					{
						//#define DOTARCSOBJECTID 70001+40000+21001
						if ((pHitObject->dwObjectNumber >= ENTITYDOTOBJECTFIRST && pHitObject->dwObjectNumber <= ENTITYDOTOBJECTLAST) || (pHitObject->dwObjectNumber > 130000 && pHitObject->dwObjectNumber < 131002))
						{
							if (iLayerMask & GGRENDERLAYERS_NORMAL)
							{
								g_hovered_dot_pobject = pHitObject;
								g_hovered_dot_entity = hovered.entity;
								g_bhovered_dot = true;
							}
						}
					}
				}
				else
				{
					if (iLayerMask & GGRENDERLAYERS_NORMAL)
					{
						g_hovered_dot_pobject = NULL;
						g_hovered_dot_entity = 0;
					}
				}
			}

			// return hit position
			*pOutX = hovered.position.x;
			*pOutY = hovered.position.y;
			*pOutZ = hovered.position.z;

			if (iLayerMask & GGRENDERLAYERS_NORMAL)
			{
				fLastHitPosition[0] = hovered.position.x;
				fLastHitPosition[1] = hovered.position.y;
				fLastHitPosition[2] = hovered.position.z;
			}

			// if normals needed
			if (pNormX)
			{
				*pNormX = hovered.normal.x;
				*pNormY = hovered.normal.y;
				*pNormZ = hovered.normal.z;
			}

			// optionally return actual object the cursor hovered over
			if (pHitEntity) *pHitEntity = hovered.entity;

			// report a hit
			bHitSuccess = true;
		}
	}
	if ((iLayerMask & GGRENDERLAYERS_TERRAIN) != 0)
	{
		float fDistToObjectHit = -1;
		if (bHitSuccess == true)
		{
			float fDX = *pOutX - CameraPositionX(0);
			float fDY = *pOutY - CameraPositionY(0);
			float fDZ = *pOutZ - CameraPositionZ(0);
			fDistToObjectHit = sqrt(fabs(fDX * fDX) + fabs(fDY * fDY) + fabs(fDZ * fDZ));
		}
		float pTerrOutX, pTerrOutY, pTerrOutZ, pTerrNormX, pTerrNormY, pTerrNormZ;
		if (GGTerrain::GGTerrain_RayCast(pickRay, &pTerrOutX, &pTerrOutY, &pTerrOutZ, &pTerrNormX, &pTerrNormY, &pTerrNormZ, 0))
		{
			fLastTerrainHitX = pTerrOutX, fLastTerrainHitY = pTerrOutY, fLastTerrainHitZ = pTerrOutZ;

			float fDX = pTerrOutX - CameraPositionX(0);
			float fDY = pTerrOutY - CameraPositionY(0);
			float fDZ = pTerrOutZ - CameraPositionZ(0);
			float fDist = sqrt(fabs(fDX * fDX) + fabs(fDY * fDY) + fabs(fDZ * fDZ));
			if (fDist < fDistToObjectHit || fDistToObjectHit == -1)
			{
				// if terrain closer than object hit, we register a terrain detection instead
				if (pHitEntity) *pHitEntity = 0;
				*pOutX = pTerrOutX;
				*pOutY = pTerrOutY;
				*pOutZ = pTerrOutZ;
				if (pNormX)
				{
					*pNormX = pTerrNormX;
					*pNormY = pTerrNormY;
					*pNormZ = pTerrNormZ;
				}
				bHitSuccess = true;
			}
		}
		else
		{
			fLastTerrainHitX = 0, fLastTerrainHitY = 0, fLastTerrainHitZ = 0;
		}
	}

	// no entity hovering over, but still want to move the cursor line in visual logic system
	if (g_hovered_entity == 0)
	{
		if (iLayerMask & GGRENDERLAYERS_NORMAL)
		{
			fLastHitPosition[0] = *pOutX;
			fLastHitPosition[1] = *pOutY;
			fLastHitPosition[2] = *pOutZ;
		}
	}
	// return success flag
	return bHitSuccess;
}

bool WickedCall_GetPick2_Thread(float fMouseX, float fMouseY, float* pOutX, float* pOutY, float* pOutZ, float* pNormX, float* pNormY, float* pNormZ, uint64_t* pHitEntity, int iLayerMask)
{
	// Use wicked mouse pointer to determine intersection with solid geometry (for terrain and entity detection)
	// PE: We got hits from hidden objects like "widgets" , now ignore hidden objects in WICKEDREPO.
	bool bHitSuccess = false;

	//PE: Do not do anything if mouse is not over level editor.
	//if (bImGuiGotFocus) return bHitSuccess;

	// do not wipe out hover object detection when widget plane pass happens
	if (iLayerMask & GGRENDERLAYERS_NORMAL)
	{
		g_hovered_pobject = NULL;
		g_hovered_entity = 0;
	}

	//PE: Wicked Mouse is relative to windows pos. ImGui is relative to screen.
	RAY pickRay = wiRenderer::GetPickRay((long)fMouseX, (long)fMouseY, master.masterrenderer);

	pickRay.bIgnoreNearestTriangle = true; //PE: We do not care about the closest triangle so perform early exit.

	// check scene first if flagged, then terrain which is naturally underneath
	if ((iLayerMask & GGRENDERLAYERS_NORMAL) != 0 || (iLayerMask & GGRENDERLAYERS_CURSOROBJECT) != 0 || (iLayerMask & GGRENDERLAYERS_WIDGETPLANE) != 0)
	{
		wiScene::PickResult hovered = wiScene::PickThread(pickRay, RENDERTYPE_ALL, iLayerMask);
		if (hovered.entity > 0)
		{
			if ((iLayerMask & GGRENDERLAYERS_NORMAL) != 0)
			{
				sObject* pHitObject = m_ObjectManager.FindObjectFromWickedObjectEntityID(hovered.entity);
				if (pHitObject)
				{
					bool ObjectIsEntity(void* pTestObject);

					//PE: Only highlight if this is a gg entity.
					bool bIsEntity = ObjectIsEntity(pHitObject);
					if (bIsEntity)
					{
						if (iLayerMask & GGRENDERLAYERS_NORMAL)
						{
							g_hovered_pobject = pHitObject;
							g_hovered_entity = hovered.entity;
							g_hovered_dot_pobject = NULL;
							g_hovered_dot_entity = 0;
						}
					}
					else
					{
						//#define DOTARCSOBJECTID 70001+40000+21001
						if ((pHitObject->dwObjectNumber >= ENTITYDOTOBJECTFIRST && pHitObject->dwObjectNumber <= ENTITYDOTOBJECTLAST) || (pHitObject->dwObjectNumber > 130000 && pHitObject->dwObjectNumber < 131002))
						{
							if (iLayerMask & GGRENDERLAYERS_NORMAL)
							{
								g_hovered_dot_pobject = pHitObject;
								g_hovered_dot_entity = hovered.entity;
								g_bhovered_dot = true;
							}
						}
					}
				}
				else
				{
					if (iLayerMask & GGRENDERLAYERS_NORMAL)
					{
						g_hovered_dot_pobject = NULL;
						g_hovered_dot_entity = 0;
					}
				}
			}

			// return hit position
			*pOutX = hovered.position.x;
			*pOutY = hovered.position.y;
			*pOutZ = hovered.position.z;

			if (iLayerMask & GGRENDERLAYERS_NORMAL)
			{
				fLastHitPosition[0] = hovered.position.x;
				fLastHitPosition[1] = hovered.position.y;
				fLastHitPosition[2] = hovered.position.z;
			}

			// if normals needed
			if (pNormX)
			{
				*pNormX = hovered.normal.x;
				*pNormY = hovered.normal.y;
				*pNormZ = hovered.normal.z;
			}

			// optionally return actual object the cursor hovered over
			if (pHitEntity) *pHitEntity = hovered.entity;

			// report a hit
			bHitSuccess = true;
		}
	}
	if ((iLayerMask & GGRENDERLAYERS_TERRAIN) != 0)
	{
		float fDistToObjectHit = -1;
		if (bHitSuccess == true)
		{
			float fDX = *pOutX - CameraPositionX(0);
			float fDY = *pOutY - CameraPositionY(0);
			float fDZ = *pOutZ - CameraPositionZ(0);
			fDistToObjectHit = sqrt(fabs(fDX * fDX) + fabs(fDY * fDY) + fabs(fDZ * fDZ));
		}
		float pTerrOutX, pTerrOutY, pTerrOutZ, pTerrNormX, pTerrNormY, pTerrNormZ;
		if (GGTerrain::GGTerrain_RayCast(pickRay, &pTerrOutX, &pTerrOutY, &pTerrOutZ, &pTerrNormX, &pTerrNormY, &pTerrNormZ, 0))
		{
			fLastTerrainHitX = pTerrOutX, fLastTerrainHitY = pTerrOutY, fLastTerrainHitZ = pTerrOutZ;

			float fDX = pTerrOutX - CameraPositionX(0);
			float fDY = pTerrOutY - CameraPositionY(0);
			float fDZ = pTerrOutZ - CameraPositionZ(0);
			float fDist = sqrt(fabs(fDX * fDX) + fabs(fDY * fDY) + fabs(fDZ * fDZ));
			if (fDist < fDistToObjectHit || fDistToObjectHit == -1)
			{
				// if terrain closer than object hit, we register a terrain detection instead
				if (pHitEntity) *pHitEntity = 0;
				*pOutX = pTerrOutX;
				*pOutY = pTerrOutY;
				*pOutZ = pTerrOutZ;
				if (pNormX)
				{
					*pNormX = pTerrNormX;
					*pNormY = pTerrNormY;
					*pNormZ = pTerrNormZ;
				}
				bHitSuccess = true;
			}
		}
		else
		{
			fLastTerrainHitX = 0, fLastTerrainHitY = 0, fLastTerrainHitZ = 0;
		}
	}

	// no entity hovering over, but still want to move the cursor line in visual logic system
	if (g_hovered_entity == 0)
	{
		if (iLayerMask & GGRENDERLAYERS_NORMAL)
		{
			fLastHitPosition[0] = *pOutX;
			fLastHitPosition[1] = *pOutY;
			fLastHitPosition[2] = *pOutZ;
		}
	}

	// return success flag
	return bHitSuccess;
}
#endif

bool WickedCall_GetPick2(float fMouseX, float fMouseY, float* pOutX, float* pOutY, float* pOutZ, float* pNormX, float* pNormY, float* pNormZ, uint64_t* pHitEntity, int iLayerMask)
{
	// Use wicked mouse pointer to determine intersection with solid geometry (for terrain and entity detection)
	// PE: We got hits from hidden objects like "widgets" , now ignore hidden objects in WICKEDREPO.
	bool bHitSuccess = false;

	//PE: Do not do anything if mouse is not over level editor.
	if (bImGuiGotFocus) return bHitSuccess;

	// do not wipe out hover object detection when widget plane pass happens
	if (iLayerMask & GGRENDERLAYERS_NORMAL)
	{
		g_hovered_pobject = NULL;
		g_hovered_entity = 0;
	}

	//PE: Wicked Mouse is relative to windows pos. ImGui is relative to screen.
	RAY pickRay = wiRenderer::GetPickRay((long)fMouseX, (long)fMouseY, master.masterrenderer);

	pickRay.bIgnoreNearestTriangle = true; //PE: We do not care about the closest triangle so perform early exit.
	
	// check scene first if flagged, then terrain which is naturally underneath
	if ((iLayerMask & GGRENDERLAYERS_NORMAL) != 0 || (iLayerMask & GGRENDERLAYERS_CURSOROBJECT) != 0 || (iLayerMask & GGRENDERLAYERS_WIDGETPLANE) != 0)
	{
#ifdef PICKBVHTHREADED
		wiScene::PickResult hovered;
			hovered = wiScene::PickThread(pickRay, RENDERTYPE_ALL, iLayerMask);
#else
		wiScene::PickResult hovered = wiScene::Pick(pickRay, RENDERTYPE_ALL, iLayerMask);
#endif
		if (hovered.entity > 0)
		{
			if ((iLayerMask & GGRENDERLAYERS_NORMAL) != 0)
			{
				sObject* pHitObject = m_ObjectManager.FindObjectFromWickedObjectEntityID(hovered.entity);
				if (pHitObject)
				{
					bool ObjectIsEntity(void* pTestObject);

					//PE: Only highlight if this is a gg entity.
					bool bIsEntity = ObjectIsEntity(pHitObject);
					if (bIsEntity)
					{
						if (iLayerMask & GGRENDERLAYERS_NORMAL)
						{
							g_hovered_pobject = pHitObject;
							g_hovered_entity = hovered.entity;
							g_hovered_dot_pobject = NULL;
							g_hovered_dot_entity = 0;
						}
					}
					else
					{
						//#define DOTARCSOBJECTID 70001+40000+21001
						if ((pHitObject->dwObjectNumber >= ENTITYDOTOBJECTFIRST && pHitObject->dwObjectNumber <= ENTITYDOTOBJECTLAST) || (pHitObject->dwObjectNumber > 130000 && pHitObject->dwObjectNumber < 131002))
						{
							if (iLayerMask & GGRENDERLAYERS_NORMAL)
							{
								g_hovered_dot_pobject = pHitObject;
								g_hovered_dot_entity = hovered.entity;
								g_bhovered_dot = true;
							}
						}
					}
				}
				else
				{
					if (iLayerMask & GGRENDERLAYERS_NORMAL)
					{
						g_hovered_dot_pobject = NULL;
						g_hovered_dot_entity = 0;
					}
				}
			}

			// return hit position
			*pOutX = hovered.position.x;
			*pOutY = hovered.position.y;
			*pOutZ = hovered.position.z;

			if (iLayerMask & GGRENDERLAYERS_NORMAL)
			{
				fLastHitPosition[0] = hovered.position.x;
				fLastHitPosition[1] = hovered.position.y;
				fLastHitPosition[2] = hovered.position.z;
			}

			// if normals needed
			if (pNormX)
			{
				*pNormX = hovered.normal.x;
				*pNormY = hovered.normal.y;
				*pNormZ = hovered.normal.z;
			}

			// optionally return actual object the cursor hovered over
			if (pHitEntity) *pHitEntity = hovered.entity;

			// report a hit
			bHitSuccess = true;
		}
	}
	if ((iLayerMask & GGRENDERLAYERS_TERRAIN) != 0)
	{
		float fDistToObjectHit = -1;
		if (bHitSuccess == true)
		{
			float fDX = *pOutX - CameraPositionX(0);
			float fDY = *pOutY - CameraPositionY(0);
			float fDZ = *pOutZ - CameraPositionZ(0);
			fDistToObjectHit = sqrt(fabs(fDX * fDX) + fabs(fDY * fDY) + fabs(fDZ * fDZ));
		}
		float pTerrOutX, pTerrOutY, pTerrOutZ, pTerrNormX, pTerrNormY, pTerrNormZ;
		if (GGTerrain::GGTerrain_RayCast(pickRay, &pTerrOutX, &pTerrOutY, &pTerrOutZ, &pTerrNormX, &pTerrNormY, &pTerrNormZ, 0))
		{
			fLastTerrainHitX = pTerrOutX, fLastTerrainHitY = pTerrOutY, fLastTerrainHitZ = pTerrOutZ;

			float fDX = pTerrOutX - CameraPositionX(0);
			float fDY = pTerrOutY - CameraPositionY(0);
			float fDZ = pTerrOutZ - CameraPositionZ(0);
			float fDist = sqrt(fabs(fDX * fDX) + fabs(fDY * fDY) + fabs(fDZ * fDZ));
			if (fDist < fDistToObjectHit || fDistToObjectHit == -1)
			{
				// if terrain closer than object hit, we register a terrain detection instead
				if (pHitEntity) *pHitEntity = 0;
				*pOutX = pTerrOutX;
				*pOutY = pTerrOutY;
				*pOutZ = pTerrOutZ;
				if (pNormX)
				{
					*pNormX = pTerrNormX;
					*pNormY = pTerrNormY;
					*pNormZ = pTerrNormZ;
				}
				bHitSuccess = true;
			}
		}
		else
		{
			fLastTerrainHitX = 0, fLastTerrainHitY = 0, fLastTerrainHitZ = 0;
		}
	}

	// no entity hovering over, but still want to move the cursor line in visual logic system
	if (g_hovered_entity == 0)
	{
		if (iLayerMask & GGRENDERLAYERS_NORMAL)
		{
			fLastHitPosition[0] = *pOutX;
			fLastHitPosition[1] = *pOutY;
			fLastHitPosition[2] = *pOutZ;
		}
	}
	// return success flag
	return bHitSuccess;
}

#ifdef PICKBVHTHREADED
bool WickedCall_GetPick2_OLD(float fMouseX, float fMouseY, float* pOutX, float* pOutY, float* pOutZ, float* pNormX, float* pNormY, float* pNormZ, uint64_t* pHitEntity, int iLayerMask)
{
	// Use wicked mouse pointer to determine intersection with solid geometry (for terrain and entity detection)
	// PE: We got hits from hidden objects like "widgets" , now ignore hidden objects in WICKEDREPO.
	bool bHitSuccess = false;

	//PE: Do not do anything if mouse is not over level editor.
	//if (bImGuiGotFocus) return bHitSuccess;

	// do not wipe out hover object detection when widget plane pass happens
	if (iLayerMask & GGRENDERLAYERS_NORMAL)
	{
		g_hovered_pobject = NULL;
		g_hovered_entity = 0;
	}

	//PE: Wicked Mouse is relative to windows pos. ImGui is relative to screen.
	RAY pickRay = wiRenderer::GetPickRay((long)fMouseX, (long)fMouseY, master.masterrenderer);

	// check scene first if flagged, then terrain which is naturally underneath
	if ((iLayerMask & GGRENDERLAYERS_NORMAL) != 0 || (iLayerMask & GGRENDERLAYERS_CURSOROBJECT) != 0 || (iLayerMask & GGRENDERLAYERS_WIDGETPLANE) != 0)
	{
		wiScene::PickResult hovered = wiScene::Pick_OLD(pickRay, RENDERTYPE_ALL, iLayerMask);
		if (hovered.entity > 0)
		{
			if ((iLayerMask & GGRENDERLAYERS_NORMAL) != 0)
			{
				sObject* pHitObject = m_ObjectManager.FindObjectFromWickedObjectEntityID(hovered.entity);
				if (pHitObject)
				{
					bool ObjectIsEntity(void* pTestObject);

					//PE: Only highlight if this is a gg entity.
					bool bIsEntity = ObjectIsEntity(pHitObject);
					if (bIsEntity)
					{
						if (iLayerMask & GGRENDERLAYERS_NORMAL)
						{
							g_hovered_pobject = pHitObject;
							g_hovered_entity = hovered.entity;
							g_hovered_dot_pobject = NULL;
							g_hovered_dot_entity = 0;
						}
					}
					else
					{
						//#define DOTARCSOBJECTID 70001+40000+21001
						if ((pHitObject->dwObjectNumber >= ENTITYDOTOBJECTFIRST && pHitObject->dwObjectNumber <= ENTITYDOTOBJECTLAST) || (pHitObject->dwObjectNumber > 130000 && pHitObject->dwObjectNumber < 131002))
						{
							if (iLayerMask & GGRENDERLAYERS_NORMAL)
							{
								g_hovered_dot_pobject = pHitObject;
								g_hovered_dot_entity = hovered.entity;
								g_bhovered_dot = true;
							}
						}
					}
				}
				else
				{
					if (iLayerMask & GGRENDERLAYERS_NORMAL)
					{
						g_hovered_dot_pobject = NULL;
						g_hovered_dot_entity = 0;
					}
				}
			}

			// return hit position
			*pOutX = hovered.position.x;
			*pOutY = hovered.position.y;
			*pOutZ = hovered.position.z;

			if (iLayerMask & GGRENDERLAYERS_NORMAL)
			{
				fLastHitPosition[0] = hovered.position.x;
				fLastHitPosition[1] = hovered.position.y;
				fLastHitPosition[2] = hovered.position.z;
			}

			// if normals needed
			if (pNormX)
			{
				*pNormX = hovered.normal.x;
				*pNormY = hovered.normal.y;
				*pNormZ = hovered.normal.z;
			}

			// optionally return actual object the cursor hovered over
			if (pHitEntity) *pHitEntity = hovered.entity;

			// report a hit
			bHitSuccess = true;
		}
	}
	if ((iLayerMask & GGRENDERLAYERS_TERRAIN) != 0)
	{
		float fDistToObjectHit = -1;
		if (bHitSuccess == true)
		{
			float fDX = *pOutX - CameraPositionX(0);
			float fDY = *pOutY - CameraPositionY(0);
			float fDZ = *pOutZ - CameraPositionZ(0);
			fDistToObjectHit = sqrt(fabs(fDX * fDX) + fabs(fDY * fDY) + fabs(fDZ * fDZ));
		}
		float pTerrOutX, pTerrOutY, pTerrOutZ, pTerrNormX, pTerrNormY, pTerrNormZ;
		if (GGTerrain::GGTerrain_RayCast(pickRay, &pTerrOutX, &pTerrOutY, &pTerrOutZ, &pTerrNormX, &pTerrNormY, &pTerrNormZ, 0))
		{
			fLastTerrainHitX = pTerrOutX, fLastTerrainHitY = pTerrOutY, fLastTerrainHitZ = pTerrOutZ;

			float fDX = pTerrOutX - CameraPositionX(0);
			float fDY = pTerrOutY - CameraPositionY(0);
			float fDZ = pTerrOutZ - CameraPositionZ(0);
			float fDist = sqrt(fabs(fDX * fDX) + fabs(fDY * fDY) + fabs(fDZ * fDZ));
			if (fDist < fDistToObjectHit || fDistToObjectHit == -1)
			{
				// if terrain closer than object hit, we register a terrain detection instead
				if (pHitEntity) *pHitEntity = 0;
				*pOutX = pTerrOutX;
				*pOutY = pTerrOutY;
				*pOutZ = pTerrOutZ;
				if (pNormX)
				{
					*pNormX = pTerrNormX;
					*pNormY = pTerrNormY;
					*pNormZ = pTerrNormZ;
				}
				bHitSuccess = true;
			}
		}
		else
		{
			fLastTerrainHitX = 0, fLastTerrainHitY = 0, fLastTerrainHitZ = 0;
		}
	}

	// no entity hovering over, but still want to move the cursor line in visual logic system
	if (g_hovered_entity == 0)
	{
		if (iLayerMask & GGRENDERLAYERS_NORMAL)
		{
			fLastHitPosition[0] = *pOutX;
			fLastHitPosition[1] = *pOutY;
			fLastHitPosition[2] = *pOutZ;
		}
	}

	// return success flag
	return bHitSuccess;
}
#endif

bool WickedCall_GetPick(float* pOutX, float* pOutY, float* pOutZ, float* pNormX, float* pNormY, float* pNormZ, uint64_t* pHitEntity, int iLayerMask)
{
	XMFLOAT4 currentMouse = wiInput::GetPointer();
	bool res = WickedCall_GetPick2(currentMouse.x, currentMouse.y, pOutX, pOutY, pOutZ, pNormX, pNormY, pNormZ, pHitEntity, iLayerMask);;
	return res;
}

bool WickedCall_SentRay(float originx, float originy, float originz, float directionx, float directiony, float directionz,float* pOutX, float* pOutY, float* pOutZ, float* pNormX, float* pNormY, float* pNormZ, uint64_t* pHitEntity, int iLayerMask)
{
	//PE: Sent ray using wicked.
	XMFLOAT4 currentMouse = wiInput::GetPointer();
	RAY pickRay;
	XMFLOAT3 direction_inverse;
	pickRay.origin.x = originx;
	pickRay.origin.y = originy;
	pickRay.origin.z = originz;
	pickRay.direction.x = directionx;
	pickRay.direction.y = directiony;
	pickRay.direction.z = directionz;
	XMStoreFloat3(&direction_inverse, XMVectorDivide(XMVectorReplicate(1.0f), XMVectorSet(directionx, directiony, directionz,1.0f)));
	pickRay.direction_inverse = direction_inverse;
#ifdef PICKBVHTHREADED
	wiScene::PickResult hovered = wiScene::PickThread(pickRay, RENDERTYPE_ALL, iLayerMask);
#else
	wiScene::PickResult hovered = wiScene::Pick(pickRay, RENDERTYPE_ALL, iLayerMask);
#endif
	if (hovered.entity > 0)
	{
		sObject* pHitObject = m_ObjectManager.FindObjectFromWickedObjectEntityID(hovered.entity);

		if (pHitObject)
		{
			bool ObjectIsEntity(void* pTestObject);

			//PE: Only highlight if this is a gg entity.
			bool bIsEntity = ObjectIsEntity(pHitObject);
			if (bIsEntity) {
				g_ray_pobject = pHitObject;
			}
		}
		else {
			g_ray_pobject = NULL;
		}

		// return hit position
		*pOutX = hovered.position.x;
		*pOutY = hovered.position.y;
		*pOutZ = hovered.position.z;

		fLastHitPosition[0] = hovered.position.x;
		fLastHitPosition[1] = hovered.position.y;
		fLastHitPosition[2] = hovered.position.z;

		// if normals needed
		if (pNormX)
		{
			*pNormX = hovered.normal.x;
			*pNormY = hovered.normal.y;
			*pNormZ = hovered.normal.z;
		}

		// optionally return actual object the cursor hovered over
		if (pHitEntity) *pHitEntity = hovered.entity;

		// report a hit
		return true;
	}
	else
	{
		// report a miss
		g_ray_pobject = NULL;
		return false;
	}
}

bool WickedCall_SentRay2(float originx, float originy, float originz, float directionx, float directiony, float directionz, float* pOutX, float* pOutY, float* pOutZ, float* pNormX, float* pNormY, float* pNormZ, uint64_t* pHitEntity, int iLayerMask)
{
	if (iLayerMask & GGRENDERLAYERS_NORMAL)
	{
		g_hovered_pobject = NULL;
		g_hovered_entity = 0;
	}

	RAY pickRay;
	XMFLOAT3 direction_inverse;
	pickRay.origin.x = originx;
	pickRay.origin.y = originy;
	pickRay.origin.z = originz;
	pickRay.direction.x = directionx;
	pickRay.direction.y = directiony;
	pickRay.direction.z = directionz;
	XMStoreFloat3(&direction_inverse, XMVectorDivide(XMVectorReplicate(1.0f), XMVectorSet(directionx, directiony, directionz, 1.0f)));
	pickRay.direction_inverse = direction_inverse;

	// check scene first if flagged, then terrain which is naturally underneath
	if ((iLayerMask & GGRENDERLAYERS_NORMAL) != 0 || (iLayerMask & GGRENDERLAYERS_CURSOROBJECT) != 0 || (iLayerMask & GGRENDERLAYERS_WIDGETPLANE) != 0)
	{
#ifdef PICKBVHTHREADED
		wiScene::PickResult hovered = wiScene::PickThread(pickRay, RENDERTYPE_ALL, iLayerMask);
#else
		wiScene::PickResult hovered = wiScene::Pick(pickRay, RENDERTYPE_ALL, iLayerMask);
#endif
		if (hovered.entity > 0)
		{
			if ((iLayerMask & GGRENDERLAYERS_NORMAL) != 0)
			{
				sObject* pHitObject = m_ObjectManager.FindObjectFromWickedObjectEntityID(hovered.entity);
				if (pHitObject)
				{
					bool ObjectIsEntity(void* pTestObject);

					//PE: Only highlight if this is a gg entity.
					bool bIsEntity = ObjectIsEntity(pHitObject);
					if (bIsEntity)
					{
						if (iLayerMask & GGRENDERLAYERS_NORMAL)
						{
							g_hovered_pobject = pHitObject;
							g_hovered_entity = hovered.entity;
							g_hovered_dot_pobject = NULL;
							g_hovered_dot_entity = 0;
						}
					}
					else
					{
						//#define DOTARCSOBJECTID 70001+40000+21001
						if ((pHitObject->dwObjectNumber >= ENTITYDOTOBJECTFIRST && pHitObject->dwObjectNumber <= ENTITYDOTOBJECTLAST) || (pHitObject->dwObjectNumber > 130000 && pHitObject->dwObjectNumber < 131002))
						{
							if (iLayerMask & GGRENDERLAYERS_NORMAL)
							{
								g_hovered_dot_pobject = pHitObject;
								g_hovered_dot_entity = hovered.entity;
							}
						}
					}
				}
				else
				{
					if (iLayerMask & GGRENDERLAYERS_NORMAL)
					{
						g_hovered_dot_pobject = NULL;
						g_hovered_dot_entity = 0;
					}
				}
			}

			// return hit position
			*pOutX = hovered.position.x;
			*pOutY = hovered.position.y;
			*pOutZ = hovered.position.z;

			if (iLayerMask & GGRENDERLAYERS_NORMAL)
			{
				fLastHitPosition[0] = hovered.position.x;
				fLastHitPosition[1] = hovered.position.y;
				fLastHitPosition[2] = hovered.position.z;
			}

			// if normals needed
			if (pNormX)
			{
				*pNormX = hovered.normal.x;
				*pNormY = hovered.normal.y;
				*pNormZ = hovered.normal.z;
			}

			// optionally return actual object the cursor hovered over
			if (pHitEntity) *pHitEntity = hovered.entity;

			// report a hit
			return true;
		}
	}
	if ((iLayerMask & GGRENDERLAYERS_TERRAIN) != 0)
	{
		if (GGTerrain::GGTerrain_RayCast(pickRay, pOutX, pOutY, pOutZ, pNormX, pNormY, pNormZ, 0))
		{
			fLastTerrainHitX = *pOutX, fLastTerrainHitY = *pOutY, fLastTerrainHitZ = *pOutZ;
			return true;
		}
		else
		{
			fLastTerrainHitX = 0, fLastTerrainHitY = 0, fLastTerrainHitZ = 0;
		}

	}
	return false;
}

// the limb (frame index) of the object the last WickedCall_SentRay4 hit, -1 if none; IntersectAllEx reports it
int g_iWickedCallRayLimbHit = -1;

bool WickedCall_SentRay4(float originx, float originy, float originz, float directionx, float directiony, float directionz, float fDistanceOfRay, float* pOutX, float* pOutY, float* pOutZ, float* pNormX, float* pNormY, float* pNormZ, DWORD* pdwObjectNumberHit, bool bOpaqueOnly)
{
	g_iWickedCallRayLimbHit = -1;
	// ray cast specifically used by game loop to find accurate position of animating objects (performant?)
	RAY pickRay;
	XMFLOAT3 direction_inverse;
	pickRay.origin.x = originx;
	pickRay.origin.y = originy;
	pickRay.origin.z = originz;
	pickRay.direction.x = directionx;
	pickRay.direction.y = directiony;
	pickRay.direction.z = directionz;
	XMStoreFloat3(&direction_inverse, XMVectorDivide(XMVectorReplicate(1.0f), XMVectorSet(directionx, directiony, directionz, 1.0f)));
	pickRay.direction_inverse = direction_inverse;
	pickRay.TMax = fDistanceOfRay; // boxes beyond the end are skipped (hits there were dropped anyway)
	uint32_t checkType = RENDERTYPE_ALL;
	//PE: @Lee we have no checks on transparent objects, we cant shoot glass, no impact effects , no killing pradator ...
	if (bOpaqueOnly == true) checkType = RENDERTYPE_OPAQUE | RENDERTYPE_TRANSPARENT;
	double dPickStart = WickedCall_ProbeNow();
#ifdef PICKBVHTHREADED
	wiScene::PickResult hit = wiScene::PickThread(pickRay, checkType, GGRENDERLAYERS_NORMAL);
#else
	wiScene::PickResult hit = wiScene::Pick(pickRay, checkType, GGRENDERLAYERS_NORMAL);
#endif
	WickedCall_ProbeAdd(WICKEDCALL_PROBE_PICK_WICKED, WickedCall_ProbeNow() - dPickStart);
	if (hit.entity > 0)
	{
		float fDX = hit.position.x - originx;
		float fDY = hit.position.y - originy;
		float fDZ = hit.position.z - originz;
		float fDistOfHit = sqrt(fabs(fDX*fDX)+fabs(fDY*fDY)+fabs(fDZ*fDZ));
		if (fDistOfHit <= fDistanceOfRay)
		{
			WickedCallProbeScope probeLookup(WICKEDCALL_PROBE_PICK_LOOKUP);
			sObject* pHitObject = m_ObjectManager.FindObjectFromWickedObjectEntityID(hit.entity);
			if (pHitObject) *pdwObjectNumberHit = pHitObject->dwObjectNumber;
			if (pHitObject && pHitObject->ppFrameList)
			{
				for (int iFrame = 0; iFrame < pHitObject->iFrameCount; iFrame++)
				{
					if (pHitObject->ppFrameList[iFrame] && pHitObject->ppFrameList[iFrame]->wickedobjindex == hit.entity)
					{
						g_iWickedCallRayLimbHit = iFrame;
						// and for IntersectGetLastHitFrame / IntersectGetLastHitBone (this runs on the main thread only)
						extern std::unordered_map<int, sFrame*> lastHitFrame;
						if (lastHitFrame.size() > 100) lastHitFrame.clear();
						lastHitFrame[pHitObject->dwObjectNumber] = pHitObject->ppFrameList[iFrame];
						break;
					}
				}
			}
			*pOutX = hit.position.x;
			*pOutY = hit.position.y;
			*pOutZ = hit.position.z;
			if (pNormX)
			{
				*pNormX = hit.normal.x;
				*pNormY = hit.normal.y;
				*pNormZ = hit.normal.z;
			}
			return true;
		}
	}
	return false;
}

#ifdef PICKBVHTHREADED
bool WickedCall_SentRay4_ThreadSafe(float originx, float originy, float originz, float directionx, float directiony, float directionz, float fDistanceOfRay, float* pOutX, float* pOutY, float* pOutZ, float* pNormX, float* pNormY, float* pNormZ, DWORD* pdwObjectNumberHit, bool bOpaqueOnly, sObject* pIgnore1, sObject* pIgnore2)
{
	// ray cast specifically used by game loop to find accurate position of animating objects (performant?)
	RAY pickRay;
	XMFLOAT3 direction_inverse;
	pickRay.origin.x = originx;
	pickRay.origin.y = originy;
	pickRay.origin.z = originz;
	pickRay.direction.x = directionx;
	pickRay.direction.y = directiony;
	pickRay.direction.z = directionz;
	XMStoreFloat3(&direction_inverse, XMVectorDivide(XMVectorReplicate(1.0f), XMVectorSet(directionx, directiony, directionz, 1.0f)));
	pickRay.direction_inverse = direction_inverse;
	pickRay.TMax = fDistanceOfRay; // boxes beyond the end are skipped (hits there were dropped anyway)
	uint32_t checkType = RENDERTYPE_ALL;
	//PE: @Lee we have no checks on transparent objects, we cant shoot glass, no impact effects , no killing pradator ...
	if (bOpaqueOnly == true) checkType = RENDERTYPE_OPAQUE | RENDERTYPE_TRANSPARENT;

	// the objects to leave out, by their frames' Wicked objects (the main thread's IntersectAllEx moves them to another
	// layer instead, a scene change this thread must not make)
	std::vector<wiECS::Entity> exclude;
	sObject* pIgnore[2] = { pIgnore1, pIgnore2 };
	for (int o = 0; o < 2; o++)
	{
		if (!pIgnore[o]) continue;
		for (int iF = 0; iF < pIgnore[o]->iFrameCount; iF++)
		{
			if (pIgnore[o]->ppFrameList[iF] && pIgnore[o]->ppFrameList[iF]->wickedobjindex > 0) exclude.push_back(pIgnore[o]->ppFrameList[iF]->wickedobjindex);
		}
	}
	double dPickStart = WickedCall_ProbeNow();
	// GG: collision-off placements left out, as the main thread's ray (PickThread) leaves them out, so the Lua rays agree
	wiScene::PickResult hit = wiScene::Pick(pickRay, checkType, GGRENDERLAYERS_NORMAL, wiScene::GetScene(), exclude.data(), (uint32_t)exclude.size(), true);
	WickedCall_ProbeAddAnyThread(WICKEDCALL_PROBE_THREAD_PICK, WickedCall_ProbeNow() - dPickStart);
	if (hit.entity > 0)
	{
		float fDX = hit.position.x - originx;
		float fDY = hit.position.y - originy;
		float fDZ = hit.position.z - originz;
		float fDistOfHit = sqrt(fabs(fDX * fDX) + fabs(fDY * fDY) + fabs(fDZ * fDZ));
		if (fDistOfHit <= fDistanceOfRay)
		{
			sObject* pHitObject = m_ObjectManager.FindObjectFromWickedObjectEntityID(hit.entity);
			if (pHitObject) *pdwObjectNumberHit = pHitObject->dwObjectNumber;
			*pOutX = hit.position.x;
			*pOutY = hit.position.y;
			*pOutZ = hit.position.z;
			if (pNormX)
			{
				*pNormX = hit.normal.x;
				*pNormY = hit.normal.y;
				*pNormZ = hit.normal.z;
			}
			return true;
		}
	}
	return false;
}
#endif

bool WickedCall_SentRay3(float originx, float originy, float originz, float directionx, float directiony, float directionz, float fDistanceOfRay, float* pOutX, float* pOutY, float* pOutZ, float* pNormX, float* pNormY, float* pNormZ, DWORD* pdwObjectNumberHit)
{
	return WickedCall_SentRay4(originx, originy, originz, directionx, directiony, directionz, fDistanceOfRay, pOutX, pOutY, pOutZ, pNormX, pNormY, pNormZ, pdwObjectNumberHit, false);
}

void WickedCall_GetMouseDeltas(float* pfX, float* pfY)
{
	XMFLOAT4 currentMouse = wiInput::GetPointer();
	*pfX = currentMouse.x - g_lastMousePos.x;
	*pfY = currentMouse.y - g_lastMousePos.y;
	g_lastMousePos = currentMouse;
}

uint32_t WickedCall_GetTextureWidth(void* ptex)
{
	Texture* tex = (Texture*)ptex;
	return( tex->GetDesc().Width);
}
uint32_t WickedCall_GetTextureHeight(void* ptex)
{
	Texture* tex = (Texture*)ptex;
	return(tex->GetDesc().Height);
}

uint64_t WickedCall_GetFirstRootEntityID(sObject* pObject)
{
	//PE: Each frame has its own master object id.
	for (int iFrameIndex = 0; iFrameIndex < pObject->iFrameCount; iFrameIndex++)
	{
		if (pObject->ppFrameList && pObject->ppFrameList[iFrameIndex])
		{
			sFrame* pFrame = pObject->ppFrameList[iFrameIndex];
			if (pFrame && pFrame->wickedobjindex > 0)
			{
				ObjectComponent* object = wiScene::GetScene().objects.GetComponent(pFrame->wickedobjindex);
				if (object) {
					return(pFrame->wickedobjindex);
				}
			}
		}
	}
	return(0);
}

int WickedCall_GetNumberOfRootEntityIDs(sObject* pObject)
{
	int iRootNumber = 0;
	for (int iFrameIndex = 0; iFrameIndex < pObject->iFrameCount; iFrameIndex++)
	{
		sFrame* pFrame = pObject->ppFrameList[iFrameIndex];
		if (pFrame && pFrame->wickedobjindex > 0)
		{
			ObjectComponent* object = wiScene::GetScene().objects.GetComponent(pFrame->wickedobjindex);
			if (object) {
				iRootNumber++;
			}
		}
	}
	return(iRootNumber);
}

void WickedCall_SetSelectedObject(sObject* pObject)
{
	g_selected_entity = 0;
	g_selected_pobject = pObject;

	if (!pObject) {
		return;
	}
	uint64_t rootEntity = WickedCall_GetFirstRootEntityID(pObject);
	if (rootEntity > 0)
	{
		g_selected_entity = rootEntity;
		g_selected_pobject = pObject;
	}
	return;
}

// per instance multiplier (0 to 1) on the materials' emissive colour and strength (alpha). Instanced entities share
// their mesh and materials, but each has its own object components, so this changes one instance only
void WickedCall_SetObjectEmissiveTint(sObject* pObject, float fRed, float fGreen, float fBlue, float fStrength)
{
	if (!pObject) return;
	XMFLOAT4 tint = XMFLOAT4(max(0.0f, min(1.0f, fRed)), max(0.0f, min(1.0f, fGreen)), max(0.0f, min(1.0f, fBlue)), max(0.0f, min(1.0f, fStrength)));
	uint64_t rootEntity = WickedCall_GetFirstRootEntityID(pObject);
	if (rootEntity > 0)
	{
		wiScene::ObjectComponent* pWickedObject = wiScene::GetScene().objects.GetComponent(rootEntity);
		if (pWickedObject) pWickedObject->emissiveColor = tint;
	}
	for (int iF = 0; iF < pObject->iFrameCount; iF++)
	{
		if (pObject->ppFrameList && pObject->ppFrameList[iF])
		{
			uint64_t objectEntity = pObject->ppFrameList[iF]->wickedobjindex;
			if (objectEntity > 0 && rootEntity != objectEntity)
			{
				wiScene::ObjectComponent* pWickedObject = wiScene::GetScene().objects.GetComponent(objectEntity);
				if (pWickedObject) pWickedObject->emissiveColor = tint;
			}
		}
	}
}

// per instance colour multiplier (ObjectComponent::color) on every Wicked object of this DBO object; the alpha is kept
void WickedCall_SetObjectColorTint(sObject* pObject, float fRed, float fGreen, float fBlue)
{
	if (!pObject) return;
	uint64_t rootEntity = WickedCall_GetFirstRootEntityID(pObject);
	for (int iF = -1; iF < pObject->iFrameCount; iF++)
	{
		uint64_t objectEntity = rootEntity;
		if (iF >= 0)
		{
			if (!pObject->ppFrameList || !pObject->ppFrameList[iF]) continue;
			objectEntity = pObject->ppFrameList[iF]->wickedobjindex;
			if (objectEntity == rootEntity) continue;
		}
		if (objectEntity == 0) continue;
		wiScene::ObjectComponent* pWickedObject = wiScene::GetScene().objects.GetComponent(objectEntity);
		if (pWickedObject)
		{
			pWickedObject->color.x = max(0.0f, min(1.0f, fRed));
			pWickedObject->color.y = max(0.0f, min(1.0f, fGreen));
			pWickedObject->color.z = max(0.0f, min(1.0f, fBlue));
		}
	}
}

bool WickedCall_GetObjectColorTint(sObject* pObject, float* pfRed, float* pfGreen, float* pfBlue)
{
	if (!pObject) return false;
	wiScene::ObjectComponent* pWickedObject = NULL;
	uint64_t rootEntity = WickedCall_GetFirstRootEntityID(pObject);
	if (rootEntity > 0) pWickedObject = wiScene::GetScene().objects.GetComponent(rootEntity);
	for (int iF = 0; !pWickedObject && pObject->ppFrameList && iF < pObject->iFrameCount; iF++)
	{
		if (pObject->ppFrameList[iF] && pObject->ppFrameList[iF]->wickedobjindex > 0)
			pWickedObject = wiScene::GetScene().objects.GetComponent(pObject->ppFrameList[iF]->wickedobjindex);
	}
	if (!pWickedObject) return false;
	*pfRed = pWickedObject->color.x;
	*pfGreen = pWickedObject->color.y;
	*pfBlue = pWickedObject->color.z;
	return true;
}

bool WickedCall_GetObjectEmissiveTint(sObject* pObject, float* pfRed, float* pfGreen, float* pfBlue, float* pfStrength)
{
	if (!pObject) return false;
	wiScene::ObjectComponent* pWickedObject = NULL;
	uint64_t rootEntity = WickedCall_GetFirstRootEntityID(pObject);
	if (rootEntity > 0) pWickedObject = wiScene::GetScene().objects.GetComponent(rootEntity);
	for (int iF = 0; !pWickedObject && pObject->ppFrameList && iF < pObject->iFrameCount; iF++)
	{
		if (pObject->ppFrameList[iF] && pObject->ppFrameList[iF]->wickedobjindex > 0)
			pWickedObject = wiScene::GetScene().objects.GetComponent(pObject->ppFrameList[iF]->wickedobjindex);
	}
	if (!pWickedObject) return false;
	*pfRed = pWickedObject->emissiveColor.x;
	*pfGreen = pWickedObject->emissiveColor.y;
	*pfBlue = pWickedObject->emissiveColor.z;
	*pfStrength = pWickedObject->emissiveColor.w;
	return true;
}

// a limb's alpha on its own Wicked object (ObjectComponent::color.w). Below 1 the renderer fades the object by dithering it
// in the depth prepass (forceAlphatestForDithering), with no blend mode change; the instance data carries color.w times
// itself, so color.w is the square root of the alpha. Shadows are not dithered
static void WickedCall_SetFrameAlpha(sFrame* pFrame, float fColorW, bool bChildren)
{
	if (pFrame->wickedobjindex > 0)
	{
		wiScene::ObjectComponent* pWickedObject = wiScene::GetScene().objects.GetComponent(pFrame->wickedobjindex);
		if (pWickedObject) pWickedObject->color.w = fColorW;
	}
	if (bChildren)
	{
		for (sFrame* pChild = pFrame->pChild; pChild; pChild = pChild->pSibling)
			WickedCall_SetFrameAlpha(pChild, fColorW, true);
	}
}

// fAlpha 0 to 1 (1 = as made); bChildren also the limbs under it; iLimb -1 is every Wicked object of this DBO object
void WickedCall_SetLimbAlpha(sObject* pObject, int iLimb, float fAlpha, bool bChildren)
{
	if (!pObject || !pObject->ppFrameList) return;
	float fColorW = sqrt(max(0.0f, min(1.0f, fAlpha)));
	if (iLimb == -1)
	{
		uint64_t rootEntity = WickedCall_GetFirstRootEntityID(pObject);
		wiScene::ObjectComponent* pWickedObject = NULL;
		if (rootEntity > 0) pWickedObject = wiScene::GetScene().objects.GetComponent(rootEntity);
		if (pWickedObject) pWickedObject->color.w = fColorW;
		for (int iF = 0; iF < pObject->iFrameCount; iF++)
		{
			if (pObject->ppFrameList[iF]) WickedCall_SetFrameAlpha(pObject->ppFrameList[iF], fColorW, false);
		}
		return;
	}
	if (iLimb < 0 || iLimb >= pObject->iFrameCount || !pObject->ppFrameList[iLimb]) return;
	WickedCall_SetFrameAlpha(pObject->ppFrameList[iLimb], fColorW, bChildren);
}

// the limb's own Wicked object, or the first one under it (a rotor frame without a mesh)
static wiScene::ObjectComponent* WickedCall_FindFrameObject(sFrame* pFrame)
{
	if (pFrame->wickedobjindex > 0)
	{
		wiScene::ObjectComponent* pWickedObject = wiScene::GetScene().objects.GetComponent(pFrame->wickedobjindex);
		if (pWickedObject) return pWickedObject;
	}
	for (sFrame* pChild = pFrame->pChild; pChild; pChild = pChild->pSibling)
	{
		wiScene::ObjectComponent* pWickedObject = WickedCall_FindFrameObject(pChild);
		if (pWickedObject) return pWickedObject;
	}
	return NULL;
}

float WickedCall_GetLimbAlpha(sObject* pObject, int iLimb)
{
	if (!pObject || !pObject->ppFrameList || iLimb < 0 || iLimb >= pObject->iFrameCount || !pObject->ppFrameList[iLimb]) return 1.0f;
	wiScene::ObjectComponent* pWickedObject = WickedCall_FindFrameObject(pObject->ppFrameList[iLimb]);
	if (!pWickedObject) return 1.0f;
	return pWickedObject->color.w * pWickedObject->color.w;
}

// projected decals from Lua (AddProjectedDecal): Wicked decal entities, boxes that project their texture along their own Z
// onto the terrain and the objects inside them, so a scorch mark follows slopes, steps and corners. The engine keeps them,
// fades each out at the end of its life, drops the oldest past the limit, and clears the grass under those that ask.
// Visible decals come first in Wicked's per-frame entity array (256, shared with probes and lights) and use its matrix
// array (128), so the limit stays well under those, or lights would be left out
#define PROJECTEDDECAL_NORECEIVE_LAYER (1u << 30) // a model whose materials carry only this bit takes no decals
#define PROJECTEDDECAL_MAX 96
#define PROJECTEDDECAL_FACING 0.2f // the facing cutoff a new decal starts with (SetProjectedDecalFacing)
#define BLASTDECAL_FACING 0.1f // a blast decal's, towards its centre
#define BLASTDECAL_SHARPNESS 8.0f // the power sharpening a blast decal's triplanar blend (SetProjectedDecalBlend)
struct sProjectedDecal
{
	int iID = 0;
	wiECS::Entity entity = wiECS::INVALID_ENTITY;
	float fOpacity = 1.0f;
	float fLife = -1.0f; // seconds left, below 0 for no end
	float fFade = 0.0f; // the seconds its fade out takes, at the end of its life
	float fGrassRadius = 0.0f;
	XMFLOAT3 vecPosition = XMFLOAT3(0, 0, 0);
};
std::vector<sProjectedDecal> g_ProjectedDecals; // oldest first
int g_iProjectedDecalNextID = 1;
int g_iProjectedDecalLimit = 48;
bool g_bProjectedDecalGrassChanged = false;

static sProjectedDecal* WickedCall_FindProjectedDecal(int iID)
{
	for (auto& decal : g_ProjectedDecals) if (decal.iID == iID) return &decal;
	return NULL;
}

static void WickedCall_RemoveProjectedDecalAt(size_t index)
{
	if (index >= g_ProjectedDecals.size()) return;
	if (g_ProjectedDecals[index].fGrassRadius > 0) g_bProjectedDecalGrassChanged = true;
	if (g_ProjectedDecals[index].entity != wiECS::INVALID_ENTITY) wiScene::GetScene().Entity_Remove(g_ProjectedDecals[index].entity);
	g_ProjectedDecals.erase(g_ProjectedDecals.begin() + index);
}

// the decal's colour alpha: its opacity, less as it fades out at the end of its life
static void WickedCall_ApplyProjectedDecalOpacity(sProjectedDecal& decal)
{
	wiScene::MaterialComponent* material = wiScene::GetScene().materials.GetComponent(decal.entity);
	if (!material) return;
	float fAlpha = decal.fOpacity;
	if (decal.fLife >= 0 && decal.fFade > 0 && decal.fLife < decal.fFade) fAlpha *= decal.fLife / decal.fFade;
	material->baseColor.w = fAlpha;
}

// pImage is a texture path as models use them (a .dds with its mipmaps, or a .png); fSize is its width across the surface,
// nx, ny, nz the surface normal it projects along (0, 1, 0 onto the ground), fSpinDegrees its turn about that normal,
// fDepth how far along the normal it reaches in all (it fades out towards both ends), fLife seconds before it fades out
// and goes (below 0 for never). Returns its id, 0 if the texture did not load
// the normal map beside a decal's texture, "" if it has none: its name with _normal or _N (or _nrm) added, or in place of a
// _color, _D, _diffuse or _albedo ending, as a .dds or a .png, where the texture loads from (the writable folder first)
static std::string WickedCall_FindDecalNormalMap(LPSTR pImage)
{
	std::string image = pImage ? pImage : "";
	const size_t dot = image.find_last_of('.');
	const size_t slash = image.find_last_of("\\/");
	if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return "";
	std::vector<std::string> stems;
	stems.push_back(image.substr(0, dot));
	std::string lower = stems[0];
	for (char& c : lower) c = (char)tolower((unsigned char)c);
	const char* pEndings[] = { "_color", "_diffuse", "_albedo", "_d" };
	for (const char* pEnding : pEndings)
	{
		const size_t len = strlen(pEnding);
		if (lower.length() > len && lower.compare(lower.length() - len, len, pEnding) == 0)
		{
			stems.push_back(stems[0].substr(0, stems[0].length() - len));
			break;
		}
	}
	const char* pSuffixes[] = { "_normal", "_N", "_nrm" };
	const char* pExtensions[] = { ".dds", ".png" };
	for (const std::string& stem : stems)
	{
		for (const char* pSuffix : pSuffixes)
		{
			for (const char* pExtension : pExtensions)
			{
				const std::string candidate = stem + pSuffix + pExtension;
				char pReal[MAX_PATH];
				strncpy(pReal, candidate.c_str(), MAX_PATH - 1);
				pReal[MAX_PATH - 1] = 0;
				GG_GetRealPath(pReal, 0);
				const DWORD attrib = GetFileAttributesA(pReal);
				if (attrib != INVALID_FILE_ATTRIBUTES && (attrib & FILE_ATTRIBUTE_DIRECTORY) == 0) return candidate;
			}
		}
	}
	return "";
}

// a new decal entity with its texture, and the normal map beside it when there is one (WickedCall_FindDecalNormalMap; the
// renderer packs it beside the texture in the decal atlas when it is the texture's size, and GGDecalHF.hlsli lays it on the
// surface), room made for it under the limit (the oldest go first); INVALID_ENTITY if the texture did not load
static wiECS::Entity WickedCall_CreateProjectedDecalEntity(LPSTR pImage)
{
	std::shared_ptr<wiResource> image = WickedCall_LoadImage(pImage);
	if (!image || !image->texture.IsValid()) return wiECS::INVALID_ENTITY;
	const std::string normalMap = WickedCall_FindDecalNormalMap(pImage);
	std::shared_ptr<wiResource> normal;
	if (!normalMap.empty()) normal = WickedCall_LoadImage((LPSTR)normalMap.c_str());

	while ((int)g_ProjectedDecals.size() >= g_iProjectedDecalLimit && !g_ProjectedDecals.empty()) WickedCall_RemoveProjectedDecalAt(0);

	wiScene::Scene& scene = wiScene::GetScene();
	wiECS::Entity entity = scene.Entity_CreateDecal("projecteddecal", "", "");
	wiScene::MaterialComponent* material = scene.materials.GetComponent(entity);
	if (material)
	{
		material->textures[wiScene::MaterialComponent::BASECOLORMAP].name = pImage;
		material->textures[wiScene::MaterialComponent::BASECOLORMAP].resource = image;
		if (normal && normal->texture.IsValid())
		{
			material->textures[wiScene::MaterialComponent::NORMALMAP].name = normalMap;
			material->textures[wiScene::MaterialComponent::NORMALMAP].resource = normal;
		}
		material->baseColor = XMFLOAT4(1, 1, 1, 1);
		material->SetDirty();
	}
	wiScene::LayerComponent* layer = scene.layers.GetComponent(entity);
	if (layer) layer->layerMask = ~PROJECTEDDECAL_NORECEIVE_LAYER;

	// only surfaces facing along the normal take it, so it doesn't reach through a thin wall or streak an upright face
	wiScene::DecalComponent* pDecalComponent = scene.decals.GetComponent(entity);
	if (pDecalComponent) pDecalComponent->facing = PROJECTEDDECAL_FACING;
	return entity;
}

// lists a new decal (vecPosition is where its grass circle goes) and returns its id
static int WickedCall_ListProjectedDecal(wiECS::Entity entity, float fLife, XMFLOAT3 vecPosition)
{
	sProjectedDecal decal;
	decal.iID = g_iProjectedDecalNextID++;
	decal.entity = entity;
	decal.fLife = fLife;
	decal.fFade = fLife >= 0 ? min(2.0f, fLife * 0.5f) : 0.0f;
	decal.vecPosition = vecPosition;
	g_ProjectedDecals.push_back(decal);
	WickedCall_ApplyProjectedDecalOpacity(g_ProjectedDecals.back());
	return decal.iID;
}

int WickedCall_AddProjectedDecal(LPSTR pImage, float fX, float fY, float fZ, float fSize, float fNX, float fNY, float fNZ, float fSpinDegrees, float fDepth, float fLife)
{
	wiECS::Entity entity = WickedCall_CreateProjectedDecalEntity(pImage);
	if (entity == wiECS::INVALID_ENTITY) return 0;
	wiScene::Scene& scene = wiScene::GetScene();

	// the box's Z along the normal, its X and Y across the surface, turned by the spin
	XMVECTOR vecZ = XMVectorSet(fNX, fNY, fNZ, 0);
	if (XMVectorGetX(XMVector3LengthSq(vecZ)) < 0.000001f) vecZ = XMVectorSet(0, 1, 0, 0);
	vecZ = XMVector3Normalize(vecZ);
	XMVECTOR vecRef = fabsf(XMVectorGetY(vecZ)) < 0.99f ? XMVectorSet(0, 1, 0, 0) : XMVectorSet(0, 0, 1, 0);
	XMVECTOR vecX = XMVector3Normalize(XMVector3Cross(vecRef, vecZ));
	XMVECTOR vecY = XMVector3Cross(vecZ, vecX);
	float fSpin = GGToRadian(fSpinDegrees);
	XMVECTOR vecSpunX = vecX * cosf(fSpin) + vecY * sinf(fSpin);
	XMVECTOR vecSpunY = vecY * cosf(fSpin) - vecX * sinf(fSpin);
	XMMATRIX matRotation = XMMATRIX(vecSpunX, vecSpunY, vecZ, XMVectorSet(0, 0, 0, 1));
	XMFLOAT4 quaternion;
	XMStoreFloat4(&quaternion, XMQuaternionRotationMatrix(matRotation));

	if (fSize < 1.0f) fSize = 1.0f;
	if (fDepth <= 0.0f) fDepth = fSize * 0.5f;
	wiScene::TransformComponent* transform = scene.transforms.GetComponent(entity);
	if (transform)
	{
		transform->ClearTransform();
		transform->Scale(XMFLOAT3(fSize * 0.5f, fSize * 0.5f, fDepth * 0.5f));
		transform->Rotate(quaternion);
		transform->Translate(XMFLOAT3(fX, fY, fZ));
		transform->UpdateTransform();
	}

	return WickedCall_ListProjectedDecal(entity, fLife, XMFLOAT3(fX, fY, fZ));
}

// a blast decal (AddBlastDecal in Lua; GGDecalHF.hlsli): a cube of half-size fRadius round the centre fX, fY, fZ, turned
// to pAxes (its X, Y and Z, unit and at right angles, 9 floats), that paints the sphere inside it on every surface facing
// the centre, each taking the texture from the box's planes it faces most. iOcclusion holds how far the first surface lies
// along each of its six axes; iHitDirection (0 +x to 5 -z, -1 for none) and fHitClip, in the box's units, clip what lies
// behind the surface hit when it is a flat face across that axis. fGroundX, fGroundY, fGroundZ is the point hit, where its
// grass circle goes
int WickedCall_AddBlastDecal(LPSTR pImage, float fX, float fY, float fZ, float fRadius, const float* pAxes, uint32_t iOcclusion, int iHitDirection, float fHitClip, float fLife, float fGroundX, float fGroundY, float fGroundZ)
{
	wiECS::Entity entity = WickedCall_CreateProjectedDecalEntity(pImage);
	if (entity == wiECS::INVALID_ENTITY) return 0;
	wiScene::Scene& scene = wiScene::GetScene();

	wiScene::DecalComponent* pDecalComponent = scene.decals.GetComponent(entity);
	if (pDecalComponent)
	{
		pDecalComponent->blast = true;
		pDecalComponent->facing = BLASTDECAL_FACING;
		pDecalComponent->blend_sharpness = BLASTDECAL_SHARPNESS;
		pDecalComponent->occlusion = iOcclusion;
		pDecalComponent->hit_direction = iHitDirection;
		pDecalComponent->hit_clip = fHitClip;
	}

	XMMATRIX matRotation = XMMATRIX(XMVectorSet(pAxes[0], pAxes[1], pAxes[2], 0), XMVectorSet(pAxes[3], pAxes[4], pAxes[5], 0), XMVectorSet(pAxes[6], pAxes[7], pAxes[8], 0), XMVectorSet(0, 0, 0, 1));
	XMFLOAT4 quaternion;
	XMStoreFloat4(&quaternion, XMQuaternionRotationMatrix(matRotation));
	if (fRadius < 1.0f) fRadius = 1.0f;
	wiScene::TransformComponent* transform = scene.transforms.GetComponent(entity);
	if (transform)
	{
		transform->ClearTransform();
		transform->Scale(XMFLOAT3(fRadius, fRadius, fRadius));
		transform->Rotate(quaternion);
		transform->Translate(XMFLOAT3(fX, fY, fZ));
		transform->UpdateTransform();
	}

	return WickedCall_ListProjectedDecal(entity, fLife, XMFLOAT3(fGroundX, fGroundY, fGroundZ));
}

// how sharply a blast decal's surfaces take the texture from the plane they face most: a power, 1 to 64 (8 unless set).
// Higher leaves fewer surfaces blending two or three planes (fewer samples, no ghosted double image on a slope); too high
// shows a seam where the plane changes
void WickedCall_SetProjectedDecalBlend(int iID, float fSharpness)
{
	sProjectedDecal* pDecal = WickedCall_FindProjectedDecal(iID);
	if (!pDecal) return;
	wiScene::DecalComponent* pDecalComponent = wiScene::GetScene().decals.GetComponent(pDecal->entity);
	if (!pDecalComponent) return;
	if (fSharpness < 1.0f) fSharpness = 1.0f;
	if (fSharpness > 64.0f) fSharpness = 64.0f;
	pDecalComponent->blend_sharpness = fSharpness;
}

// the cosine a surface's normal must face along the decal's normal by to take it (GGDecalHF.hlsli); -1 or below lets
// every surface in its box take it. fFade is how far past the cutoff it takes to reach full strength (smoothstep), 0.01 to
// 1, so a curve that turns away fades out rather than ending in a hard line
void WickedCall_SetProjectedDecalFacing(int iID, float fCutoff, float fFade)
{
	sProjectedDecal* pDecal = WickedCall_FindProjectedDecal(iID);
	if (!pDecal) return;
	wiScene::DecalComponent* pDecalComponent = wiScene::GetScene().decals.GetComponent(pDecal->entity);
	if (!pDecalComponent) return;
	if (fCutoff <= -1.0f) fCutoff = -2.0f;
	if (fCutoff > 1.0f) fCutoff = 1.0f;
	if (fFade < 0.01f) fFade = 0.01f;
	if (fFade > 1.0f) fFade = 1.0f;
	pDecalComponent->facing = fCutoff;
	pDecalComponent->facing_fade = fFade;
}

// iID -1 removes them all
void WickedCall_RemoveProjectedDecal(int iID)
{
	for (int i = (int)g_ProjectedDecals.size() - 1; i >= 0; i--)
	{
		if (iID == -1 || g_ProjectedDecals[i].iID == iID) WickedCall_RemoveProjectedDecalAt(i);
	}
}

void WickedCall_SetProjectedDecalOpacity(int iID, float fOpacity)
{
	sProjectedDecal* pDecal = WickedCall_FindProjectedDecal(iID);
	if (!pDecal) return;
	pDecal->fOpacity = max(0.0f, min(1.0f, fOpacity));
	WickedCall_ApplyProjectedDecalOpacity(*pDecal);
}

// no grass blade is drawn within fRadius of the decal's centre (0 for none); those whose edge is nearest the camera take
// the grass kill shapes the script's boxes leave free. bTrees also removes the trees there, for the rest of the level
void WickedCall_SetProjectedDecalGrass(int iID, float fRadius, bool bTrees)
{
	sProjectedDecal* pDecal = WickedCall_FindProjectedDecal(iID);
	if (!pDecal) return;
	pDecal->fGrassRadius = max(0.0f, fRadius);
	g_bProjectedDecalGrassChanged = true;
	if (bTrees && fRadius > 0) GGTrees::GGTrees_KillCircle(pDecal->vecPosition.x, pDecal->vecPosition.y, pDecal->vecPosition.z, fRadius);
}

void WickedCall_SetProjectedDecalLimit(int iLimit)
{
	g_iProjectedDecalLimit = max(1, min(PROJECTEDDECAL_MAX, iLimit));
	while ((int)g_ProjectedDecals.size() > g_iProjectedDecalLimit) WickedCall_RemoveProjectedDecalAt(0);
}

int WickedCall_GetProjectedDecalLimit(void)
{
	return g_iProjectedDecalLimit;
}

int WickedCall_GetProjectedDecalCount(void)
{
	return (int)g_ProjectedDecals.size();
}

// once a frame in a game: ages the decals, fades out and removes those at the end of their life, and hands the grass the
// circles to clear
void WickedCall_UpdateProjectedDecals(float fSeconds)
{
	for (int i = (int)g_ProjectedDecals.size() - 1; i >= 0; i--)
	{
		sProjectedDecal& decal = g_ProjectedDecals[i];
		if (decal.fLife < 0) continue;
		decal.fLife -= fSeconds;
		if (decal.fLife <= 0) WickedCall_RemoveProjectedDecalAt(i);
		else if (decal.fLife < decal.fFade) WickedCall_ApplyProjectedDecalOpacity(decal);
	}
	if (g_bProjectedDecalGrassChanged)
	{
		std::vector<float> circles;
		for (auto& decal : g_ProjectedDecals)
		{
			if (decal.fGrassRadius <= 0) continue;
			circles.push_back(decal.vecPosition.x);
			circles.push_back(decal.vecPosition.y);
			circles.push_back(decal.vecPosition.z);
			circles.push_back(decal.fGrassRadius);
		}
		GGGrass::GGGrass_SetKillCircles(circles.empty() ? NULL : circles.data(), (int)circles.size() / 4);
		g_bProjectedDecalGrassChanged = false;
	}
}

// bReceives false: the entity's model (every entity using it, as they share its materials) takes no projected decals,
// such as characters and vehicles passing over a scorch mark
void WickedCall_SetObjectReceivesDecals(sObject* pObject, bool bReceives)
{
	if (!pObject || !pObject->ppMeshList) return;
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		sMesh* pMesh = pObject->ppMeshList[iM];
		if (!pMesh) continue;
		// an instanced mesh (a placed entity) has no material of its own and uses its master's, shared by the model
		uint64_t materialEntity = pMesh->wickedmaterialindex;
		if (materialEntity == 0) materialEntity = pMesh->master_wickedmaterialindex;
		wiScene::MaterialComponent* material = wiScene::GetScene().materials.GetComponent(materialEntity);
		if (!material) continue;
		material->layerMask = bReceives ? ~0u : PROJECTEDDECAL_NORECEIVE_LAYER;
		material->SetDirty();
	}
}

// the objects a blast decal's setup rays test, as indices into the scene's objects (WickedCall_FindDecalRayTargets); they
// hold only until the scene changes, so they are used at once
std::vector<uint32_t> g_DecalRayTargets;

// finds the objects whose bounds reach the box from pMin to pMax that a pick ray could hit (shown, colliding, opaque or
// transparent, in the normal layer) and that take projected decals (not refused by WickedCall_SetObjectReceivesDecals),
// for WickedCall_DecalRayTargetsRay. One pass over the scene's object bounds; returns how many
int WickedCall_FindDecalRayTargets(const float* pMin, const float* pMax)
{
	g_DecalRayTargets.clear();
	Scene& scene = wiScene::GetScene();
	size_t iCount = scene.aabb_objects.GetCount();
	if (iCount > scene.objects.GetCount()) iCount = scene.objects.GetCount();
	for (size_t i = 0; i < iCount; i++)
	{
		// an empty box (its min above its max) never reaches
		const AABB& aabb = scene.aabb_objects[i];
		if (aabb._max.x < pMin[0] || aabb._min.x > pMax[0]) continue;
		if (aabb._max.y < pMin[1] || aabb._min.y > pMax[1]) continue;
		if (aabb._max.z < pMin[2] || aabb._min.z > pMax[2]) continue;

		// the tests the pick makes
		const ObjectComponent& object = scene.objects[i];
		if (object.meshID == INVALID_ENTITY || object.bDisableCollision || !object.IsRenderable()) continue;
		if (!((RENDERTYPE_OPAQUE | RENDERTYPE_TRANSPARENT) & object.GetRenderTypes())) continue;
		const LayerComponent* layer = scene.layers.GetComponent(scene.aabb_objects.GetEntity(i));
		if (layer != nullptr && !(layer->GetLayerMask() & GGRENDERLAYERS_NORMAL)) continue;

		// and a material of its mesh takes decals
		const MeshComponent* mesh = scene.meshes.GetComponent(object.meshID);
		if (!mesh) continue;
		bool bReceives = false;
		for (auto& subset : mesh->subsets)
		{
			const MaterialComponent* material = scene.materials.GetComponent(subset.materialID);
			if (material && (material->layerMask & ~PROJECTEDDECAL_NORECEIVE_LAYER) != 0) { bReceives = true; break; }
		}
		if (bReceives) g_DecalRayTargets.push_back((uint32_t)i);
	}
	return (int)g_DecalRayTargets.size();
}

// the nearest surface along a ray, up to fLength, among the objects WickedCall_FindDecalRayTargets found: true with its
// distance and normal. Only those objects are tested, and no object number is looked up
bool WickedCall_DecalRayTargetsRay(const float* pFrom, const float* pDir, float fLength, float* pDistance, float* pNormal)
{
	if (g_DecalRayTargets.empty()) return false;
	RAY pickRay(XMFLOAT3(pFrom[0], pFrom[1], pFrom[2]), XMFLOAT3(pDir[0], pDir[1], pDir[2]));
	pickRay.TMax = fLength;
	wiScene::PickResult hit = wiScene::PickObjects(pickRay, g_DecalRayTargets.data(), (uint32_t)g_DecalRayTargets.size(), RENDERTYPE_OPAQUE | RENDERTYPE_TRANSPARENT, GGRENDERLAYERS_NORMAL);
	if (hit.entity == INVALID_ENTITY || hit.distance > fLength) return false;
	*pDistance = hit.distance;
	pNormal[0] = hit.normal.x; pNormal[1] = hit.normal.y; pNormal[2] = hit.normal.z;
	return true;
}

// GG: the nearest surface of one object's own meshes along a ray (pDir of unit length), up to fLength, met from the ray's
// side as every pick takes it: true with its distance, normal and limb (frame). The model of a vehicle with no physics
// body (CollisionOff), which the physics ray can't meet; hidden limbs and an object made with no collision (mode 11) are
// never met
bool WickedCall_ObjectRay(sObject* pObject, const float* pFrom, const float* pDir, float fLength, float* pDistance, float* pNormal, int* pLimb)
{
	if (!pObject || !pObject->ppFrameList) return false;
	Scene& scene = wiScene::GetScene();
	static std::vector<uint32_t> targets;
	targets.clear();
	for (int iF = 0; iF < pObject->iFrameCount; iF++)
	{
		sFrame* pFrame = pObject->ppFrameList[iF];
		if (!pFrame || pFrame->wickedobjindex == 0) continue;
		size_t i = scene.objects.GetIndex(pFrame->wickedobjindex);
		if (i < scene.objects.GetCount() && scene.objects.GetEntity(i) == pFrame->wickedobjindex) targets.push_back((uint32_t)i);
	}
	if (targets.empty()) return false;
	RAY pickRay(XMFLOAT3(pFrom[0], pFrom[1], pFrom[2]), XMFLOAT3(pDir[0], pDir[1], pDir[2]));
	pickRay.TMax = fLength;
	wiScene::PickResult hit = wiScene::PickObjects(pickRay, targets.data(), (uint32_t)targets.size(), RENDERTYPE_OPAQUE | RENDERTYPE_TRANSPARENT, ~0u);
	if (hit.entity == INVALID_ENTITY || hit.distance > fLength) return false;
	*pDistance = hit.distance;
	pNormal[0] = hit.normal.x; pNormal[1] = hit.normal.y; pNormal[2] = hit.normal.z;
	*pLimb = -1;
	for (int iF = 0; iF < pObject->iFrameCount; iF++)
	{
		sFrame* pFrame = pObject->ppFrameList[iF];
		if (pFrame && pFrame->wickedobjindex == hit.entity) { *pLimb = iF; break; }
	}
	return true;
}

// the objects a script's region rays test (WickedCall_BeginRegionRays): scene object indices, with their entities so an
// index the scene has since given to another object is skipped; they hold for the frame they were found in
std::vector<uint32_t> g_RegionRayTargets;
std::vector<wiECS::Entity> g_RegionRayEntities;
uint64_t g_uRegionRayFrame = 0;
bool g_bRegionRaysActive = false;

// finds the objects whose bounds reach the sphere that a pick ray could hit (the layer is tested by each ray); returns
// how many
int WickedCall_BeginRegionRays(float fX, float fY, float fZ, float fRadius)
{
	g_RegionRayTargets.clear();
	g_RegionRayEntities.clear();
	g_bRegionRaysActive = true;
	g_uRegionRayFrame = wiRenderer::GetDevice()->GetFrameCount();
	Scene& scene = wiScene::GetScene();
	size_t iCount = scene.aabb_objects.GetCount();
	if (iCount > scene.objects.GetCount()) iCount = scene.objects.GetCount();
	for (size_t i = 0; i < iCount; i++)
	{
		// the box's nearest point to the centre (an empty box, its min above its max, never reaches)
		const AABB& aabb = scene.aabb_objects[i];
		if (aabb._min.x > aabb._max.x) continue;
		float fDX = fX < aabb._min.x ? aabb._min.x - fX : (fX > aabb._max.x ? fX - aabb._max.x : 0.0f);
		float fDY = fY < aabb._min.y ? aabb._min.y - fY : (fY > aabb._max.y ? fY - aabb._max.y : 0.0f);
		float fDZ = fZ < aabb._min.z ? aabb._min.z - fZ : (fZ > aabb._max.z ? fZ - aabb._max.z : 0.0f);
		if (fDX * fDX + fDY * fDY + fDZ * fDZ > fRadius * fRadius) continue;

		// the tests the pick makes
		const ObjectComponent& object = scene.objects[i];
		if (object.meshID == INVALID_ENTITY || object.bDisableCollision || !object.IsRenderable()) continue;
		if (!((RENDERTYPE_OPAQUE | RENDERTYPE_TRANSPARENT) & object.GetRenderTypes())) continue;
		g_RegionRayTargets.push_back((uint32_t)i);
		g_RegionRayEntities.push_back(scene.aabb_objects.GetEntity(i));
	}
	return (int)g_RegionRayTargets.size();
}

void WickedCall_EndRegionRays(void)
{
	g_RegionRayTargets.clear();
	g_RegionRayEntities.clear();
	g_bRegionRaysActive = false;
}

// the nearest hit along a ray among the objects WickedCall_BeginRegionRays found this frame, reported as
// WickedCall_SentRay4 reports it; the objects in pIgnore (object numbers) are left out
bool WickedCall_RegionRay(float originx, float originy, float originz, float directionx, float directiony, float directionz, float fDistanceOfRay, const int* pIgnore, int iIgnoreCount, float* pOutX, float* pOutY, float* pOutZ, float* pNormX, float* pNormY, float* pNormZ, DWORD* pdwObjectNumberHit)
{
	g_iWickedCallRayLimbHit = -1;
	if (!g_bRegionRaysActive || g_uRegionRayFrame != wiRenderer::GetDevice()->GetFrameCount()) return false;

	// the objects still at their indices
	Scene& scene = wiScene::GetScene();
	static std::vector<uint32_t> targets;
	targets.clear();
	for (size_t k = 0; k < g_RegionRayTargets.size(); k++)
	{
		uint32_t i = g_RegionRayTargets[k];
		if (i < scene.aabb_objects.GetCount() && scene.aabb_objects.GetEntity(i) == g_RegionRayEntities[k]) targets.push_back(i);
	}
	if (targets.empty()) return false;

	// ignored objects leave the normal layer for the ray, as in IntersectAllEx
	for (int i = 0; i < iIgnoreCount; i++)
	{
		if (pIgnore[i] > 0 && ObjectExist(pIgnore[i]) == 1) WickedCall_SetObjectRenderLayer(GetObjectData(pIgnore[i]), GGRENDERLAYERS_CURSOROBJECT);
	}
	RAY pickRay(XMFLOAT3(originx, originy, originz), XMFLOAT3(directionx, directiony, directionz));
	pickRay.TMax = fDistanceOfRay;
	wiScene::PickResult hit = wiScene::PickObjects(pickRay, targets.data(), (uint32_t)targets.size(), RENDERTYPE_OPAQUE | RENDERTYPE_TRANSPARENT, GGRENDERLAYERS_NORMAL);
	for (int i = 0; i < iIgnoreCount; i++)
	{
		if (pIgnore[i] > 0 && ObjectExist(pIgnore[i]) == 1) WickedCall_SetObjectRenderLayer(GetObjectData(pIgnore[i]), GGRENDERLAYERS_NORMAL);
	}
	if (hit.entity == INVALID_ENTITY || hit.distance > fDistanceOfRay) return false;

	sObject* pHitObject = m_ObjectManager.FindObjectFromWickedObjectEntityID(hit.entity);
	*pdwObjectNumberHit = pHitObject ? pHitObject->dwObjectNumber : 0;
	if (pHitObject && pHitObject->ppFrameList)
	{
		for (int iFrame = 0; iFrame < pHitObject->iFrameCount; iFrame++)
		{
			if (pHitObject->ppFrameList[iFrame] && pHitObject->ppFrameList[iFrame]->wickedobjindex == hit.entity)
			{
				g_iWickedCallRayLimbHit = iFrame;
				extern std::unordered_map<int, sFrame*> lastHitFrame;
				if (lastHitFrame.size() > 100) lastHitFrame.clear();
				lastHitFrame[pHitObject->dwObjectNumber] = pHitObject->ppFrameList[iFrame];
				break;
			}
		}
	}
	*pOutX = hit.position.x;
	*pOutY = hit.position.y;
	*pOutZ = hit.position.z;
	*pNormX = hit.normal.x;
	*pNormY = hit.normal.y;
	*pNormZ = hit.normal.z;
	return true;
}

// the LOD the object draws at whatever its distance, 0 (full detail) to 3, or -1 to choose by distance again. Only a model
// with LOD levels (its _lod.dbo) has any to force; a level past its last draws its last
void WickedCall_SetObjectForceLOD(sObject* pObject, int iLOD)
{
	if (!pObject || !pObject->ppFrameList) return;
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		sFrame* pFrame = pObject->ppFrameList[i];
		if (!pFrame || pFrame->wickedobjindex == 0) continue;
		wiScene::ObjectComponent* object = wiScene::GetScene().objects.GetComponent(pFrame->wickedobjindex);
		if (object) object->forcelod = iLOD < 0 ? 0 : (uint32_t)iLOD + 1;
	}
}

// the LOD the object draws at now, 0 (full detail) to 3, and how many LOD levels its model has past full detail (0 without
// a _lod.dbo): from the first of its parts that has any
void WickedCall_GetObjectLOD(sObject* pObject, int* pLOD, int* pLevels)
{
	*pLOD = 0;
	*pLevels = 0;
	if (!pObject || !pObject->ppFrameList) return;
	for (int i = 0; i < pObject->iFrameCount; i++)
	{
		sFrame* pFrame = pObject->ppFrameList[i];
		if (!pFrame || pFrame->wickedobjindex == 0) continue;
		wiScene::ObjectComponent* object = wiScene::GetScene().objects.GetComponent(pFrame->wickedobjindex);
		if (!object) continue;
		wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(object->meshID);
		if (!mesh || mesh->lodlevels == 0) continue;
		*pLOD = (int)object->activelod;
		*pLevels = (int)mesh->lodlevels;
		return;
	}
}

// what SetEntityShaderParam and SetEntityTextureScroll changed, by material, with the material's values before the first
// change, which WickedCall_RestoreLuaMaterialChanges puts back at the level's end
struct sLuaMaterialChange
{
	float fShaderParam[7];
	float fOffsetU = 0, fOffsetV = 0;
	float fScrollU = 0, fScrollV = 0; // texture widths a second
};
std::unordered_map<uint64_t, sLuaMaterialChange> g_LuaMaterialChanges;

// the material a mesh draws with (an instance's is its master's, shared by the model), and its record, made before the
// first change
static wiScene::MaterialComponent* WickedCall_GetLuaChangedMaterial(sMesh* pMesh, sLuaMaterialChange** ppChange)
{
	uint64_t materialEntity = pMesh->wickedmaterialindex;
	if (materialEntity == 0) materialEntity = pMesh->master_wickedmaterialindex;
	wiScene::MaterialComponent* material = wiScene::GetScene().materials.GetComponent(materialEntity);
	if (!material) return NULL;
	auto it = g_LuaMaterialChanges.find(materialEntity);
	if (it == g_LuaMaterialChanges.end())
	{
		sLuaMaterialChange change;
		change.fShaderParam[0] = material->customShaderParam1;
		change.fShaderParam[1] = material->customShaderParam2;
		change.fShaderParam[2] = material->customShaderParam3;
		change.fShaderParam[3] = material->customShaderParam4;
		change.fShaderParam[4] = material->customShaderParam5;
		change.fShaderParam[5] = material->customShaderParam6;
		change.fShaderParam[6] = material->customShaderParam7;
		change.fOffsetU = material->texMulAdd.z;
		change.fOffsetV = material->texMulAdd.w;
		it = g_LuaMaterialChanges.insert(std::make_pair(materialEntity, change)).first;
	}
	*ppChange = &it->second;
	return material;
}

// a custom shader's parameter 1 to 7 (as the .fpe sets them) on each of the object's materials that has one; the model's
// materials are shared, so every entity using it changes
void WickedCall_SetObjectShaderParam(sObject* pObject, int iParam, float fValue)
{
	if (!pObject || !pObject->ppMeshList || iParam < 1 || iParam > 7) return;
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		sMesh* pMesh = pObject->ppMeshList[iM];
		if (!pMesh) continue;
		sLuaMaterialChange* pChange = NULL;
		wiScene::MaterialComponent* material = WickedCall_GetLuaChangedMaterial(pMesh, &pChange);
		if (!material || material->customShaderID < 0) continue;
		float* pParams[7] = { &material->customShaderParam1, &material->customShaderParam2, &material->customShaderParam3,
			&material->customShaderParam4, &material->customShaderParam5, &material->customShaderParam6, &material->customShaderParam7 };
		*pParams[iParam - 1] = fValue;
		material->SetDirty();
	}
}

// scrolls the object's textures by fU, fV texture widths a second (0, 0 stops them where they are), moved each frame by
// WickedCall_UpdateLuaTextureScroll; the model's materials are shared, so every entity using it scrolls
void WickedCall_SetObjectTextureScroll(sObject* pObject, float fU, float fV)
{
	if (!pObject || !pObject->ppMeshList) return;
	for (int iM = 0; iM < pObject->iMeshCount; iM++)
	{
		sMesh* pMesh = pObject->ppMeshList[iM];
		if (!pMesh) continue;
		sLuaMaterialChange* pChange = NULL;
		if (!WickedCall_GetLuaChangedMaterial(pMesh, &pChange)) continue;
		pChange->fScrollU = fU;
		pChange->fScrollV = fV;
	}
}

// once a frame in a game: each scrolling material's texture offset moves on by its speed times the frame's seconds
void WickedCall_UpdateLuaTextureScroll(float fSeconds)
{
	for (auto& it : g_LuaMaterialChanges)
	{
		sLuaMaterialChange& change = it.second;
		if (change.fScrollU == 0 && change.fScrollV == 0) continue;
		wiScene::MaterialComponent* material = wiScene::GetScene().materials.GetComponent(it.first);
		if (!material) continue;
		material->texMulAdd.z = fmodf(material->texMulAdd.z + change.fScrollU * fSeconds, 1.0f);
		material->texMulAdd.w = fmodf(material->texMulAdd.w + change.fScrollV * fSeconds, 1.0f);
		material->SetDirty();
	}
	extern void WickedCall_UpdateLuaLimbTextureScroll(float fSeconds);
	WickedCall_UpdateLuaLimbTextureScroll(fSeconds);
}

// what SetEntityLimbTextureScroll scrolls, by object number and limb: the limb's Wicked object, whose own texture offset
// (gg_texOffset, added to its material's in the shader) moves, so the model's shared material and its other placements
// are left alone
struct sLuaLimbScroll
{
	uint64_t wickedObject = 0;
	float fOffsetU = 0, fOffsetV = 0;
	float fScrollU = 0, fScrollV = 0; // texture widths a second
};
std::unordered_map<uint64_t, sLuaLimbScroll> g_LuaLimbScrolls;

static sLuaLimbScroll* WickedCall_FindLuaLimbScroll(sObject* pObject, int iLimb, bool bCreate)
{
	if (!pObject || !pObject->ppFrameList || iLimb < 0 || iLimb >= pObject->iFrameCount) return NULL;
	sFrame* pFrame = pObject->ppFrameList[iLimb];
	if (!pFrame || pFrame->wickedobjindex == 0 || !wiScene::GetScene().objects.GetComponent(pFrame->wickedobjindex)) return NULL;
	uint64_t key = ((uint64_t)pObject->dwObjectNumber << 32) | (uint32_t)iLimb;
	auto it = g_LuaLimbScrolls.find(key);
	if (it != g_LuaLimbScrolls.end() && it->second.wickedObject == pFrame->wickedobjindex) return &it->second;
	if (!bCreate) return NULL;
	sLuaLimbScroll scroll;
	scroll.wickedObject = pFrame->wickedobjindex;
	g_LuaLimbScrolls[key] = scroll;
	return &g_LuaLimbScrolls[key];
}

// scrolls the textures of one limb of the object by fU, fV texture widths a second (0, 0 stops them where they are), moved
// each frame by WickedCall_UpdateLuaLimbTextureScroll; false when the limb draws no mesh of its own
bool WickedCall_SetObjectLimbTextureScroll(sObject* pObject, int iLimb, float fU, float fV)
{
	sLuaLimbScroll* pScroll = WickedCall_FindLuaLimbScroll(pObject, iLimb, true);
	if (!pScroll) return false;
	pScroll->fScrollU = fU;
	pScroll->fScrollV = fV;
	return true;
}

// the limb's scroll speed and how far it has scrolled: pScroll[4] = du, dv, u, v
void WickedCall_GetObjectLimbTextureScroll(sObject* pObject, int iLimb, float* pScroll)
{
	sLuaLimbScroll* pFound = WickedCall_FindLuaLimbScroll(pObject, iLimb, false);
	if (!pFound) return;
	pScroll[0] = pFound->fScrollU;
	pScroll[1] = pFound->fScrollV;
	pScroll[2] = pFound->fOffsetU;
	pScroll[3] = pFound->fOffsetV;
}

// once a frame in a game: each scrolling limb's offset moves on by its speed times the frame's seconds; a limb whose object
// was deleted or rebuilt since is forgotten
void WickedCall_UpdateLuaLimbTextureScroll(float fSeconds)
{
	extern sObject** g_ObjectList;
	for (auto it = g_LuaLimbScrolls.begin(); it != g_LuaLimbScrolls.end(); )
	{
		sLuaLimbScroll& scroll = it->second;
		int iObj = (int)(it->first >> 32);
		int iLimb = (int)(it->first & 0xFFFFFFFF);
		sObject* pObject = ObjectExist(iObj) == 1 ? g_ObjectList[iObj] : NULL;
		sFrame* pFrame = (pObject && pObject->ppFrameList && iLimb < pObject->iFrameCount) ? pObject->ppFrameList[iLimb] : NULL;
		wiScene::ObjectComponent* object = NULL;
		if (pFrame && pFrame->wickedobjindex == scroll.wickedObject) object = wiScene::GetScene().objects.GetComponent(scroll.wickedObject);
		if (!object)
		{
			it = g_LuaLimbScrolls.erase(it);
			continue;
		}
		if (scroll.fScrollU != 0 || scroll.fScrollV != 0)
		{
			scroll.fOffsetU = fmodf(scroll.fOffsetU + scroll.fScrollU * fSeconds, 1.0f);
			scroll.fOffsetV = fmodf(scroll.fOffsetV + scroll.fScrollV * fSeconds, 1.0f);
			object->gg_texOffset = XMFLOAT2(scroll.fOffsetU, scroll.fOffsetV);
		}
		++it;
	}
}

// puts back what SetEntityShaderParam and SetEntityTextureScroll changed, at each level start and when a test game ends.
// Wicked reuses the ids of removed entities, so the records are put back only where the objects were kept (the editor's,
// through a test game); a standalone game has replaced the level's objects by then, and just forgets them
void WickedCall_RestoreLuaMaterialChanges(bool bObjectsKept)
{
	for (auto& it : g_LuaMaterialChanges)
	{
		if (!bObjectsKept) break;
		wiScene::MaterialComponent* material = wiScene::GetScene().materials.GetComponent(it.first);
		if (!material) continue;
		sLuaMaterialChange& change = it.second;
		material->customShaderParam1 = change.fShaderParam[0];
		material->customShaderParam2 = change.fShaderParam[1];
		material->customShaderParam3 = change.fShaderParam[2];
		material->customShaderParam4 = change.fShaderParam[3];
		material->customShaderParam5 = change.fShaderParam[4];
		material->customShaderParam6 = change.fShaderParam[5];
		material->customShaderParam7 = change.fShaderParam[6];
		material->texMulAdd.z = change.fOffsetU;
		material->texMulAdd.w = change.fOffsetV;
		material->SetDirty();
	}
	g_LuaMaterialChanges.clear();
	for (auto& it : g_LuaLimbScrolls)
	{
		if (!bObjectsKept) break;
		wiScene::ObjectComponent* object = wiScene::GetScene().objects.GetComponent(it.second.wickedObject);
		if (object) object->gg_texOffset = XMFLOAT2(0, 0);
	}
	g_LuaLimbScrolls.clear();
}

void WickedCall_SetObjectHighlightColor(sObject* pObject, bool bHighlight, int highlightColorType)
{
	uint64_t rootEntity = WickedCall_GetFirstRootEntityID(pObject);
	if (rootEntity > 0) 
	{
		wiScene::ObjectComponent* pWickedObject = wiScene::GetScene().objects.GetComponent(rootEntity);
		if (bHighlight) 
		{
			if (pWickedObject) pWickedObject->SetUserStencilRef((EDITORSTENCILREF)highlightColorType);
		}
		else 
		{
			if (pWickedObject) pWickedObject->SetUserStencilRef(EDITORSTENCILREF_CLEAR);
		}
	}
	for (int iF = 0; iF < pObject->iFrameCount; iF++)
	{
		if (pObject->ppFrameList && pObject->ppFrameList[iF])
		{
			uint64_t objectEntity = pObject->ppFrameList[iF]->wickedobjindex;
			if (objectEntity > 0 && rootEntity != objectEntity)
			{
				wiScene::ObjectComponent* pWickedObject = wiScene::GetScene().objects.GetComponent(objectEntity);
				if (bHighlight) 
				{
					if (pWickedObject) pWickedObject->SetUserStencilRef((EDITORSTENCILREF)highlightColorType);
				}
				else 
				{
					if (pWickedObject) pWickedObject->SetUserStencilRef(EDITORSTENCILREF_CLEAR);
				}
			}
		}
	}
}

void WickedCall_SetObjectHighlightRed(sObject* pObject, bool bHighlight)
{
	return WickedCall_SetObjectHighlightColor (pObject, bHighlight, (int)EDITORSTENCILREF_HIGHLIGHT_OBJECT_RED);
}

void WickedCall_SetObjectHighlightBlue(sObject* pObject, bool bHighlight)
{
	return WickedCall_SetObjectHighlightColor (pObject, bHighlight, (int)EDITORSTENCILREF_HIGHLIGHT_OBJECT_BLUE);
}

void WickedCall_SetObjectHighlight(sObject* pObject, bool bHighlight)
{
	uint64_t rootEntity = WickedCall_GetFirstRootEntityID(pObject);
	if (rootEntity > 0) 
	{
		wiScene::ObjectComponent* pWickedObject = wiScene::GetScene().objects.GetComponent(rootEntity);
		if (bHighlight) 
		{
			if (pWickedObject) pWickedObject->SetUserStencilRef(EDITORSTENCILREF_HIGHLIGHT_OBJECT);
		}
		else 
		{
			if (pWickedObject)
				pWickedObject->SetUserStencilRef(EDITORSTENCILREF_CLEAR);
		}
	}
	
	for (int iF = 0; iF < pObject->iFrameCount; iF++)
	{
		if (pObject->ppFrameList && pObject->ppFrameList[iF])
		{
			uint64_t objectEntity = pObject->ppFrameList[iF]->wickedobjindex;
			if (objectEntity > 0 && rootEntity != objectEntity)
			{
				wiScene::ObjectComponent* pWickedObject = wiScene::GetScene().objects.GetComponent(objectEntity);
				if (bHighlight) {
					if (pWickedObject) pWickedObject->SetUserStencilRef(EDITORSTENCILREF_HIGHLIGHT_OBJECT);
				}
				else {
					if (pWickedObject) pWickedObject->SetUserStencilRef(EDITORSTENCILREF_CLEAR);
				}
			}
		}
	}

}


void WickedCall_DrawObjctBox_CHECK_IF_WE_HAVE_A_GG_COLLISION_PROBLEM(sObject* pObject, XMFLOAT4 color)
{
	if (!pObject) return;

	GGMATRIX matARotation;
	GGVECTOR3 box1;
	GGMATRIX matRotateX, matRotateY, matRotateZ;
	if (pObject->position.bFreeFlightRotation)
	{
		matARotation = pObject->position.matFreeFlightRotate;
	}
	else
	{
		GGMatrixRotationX(&matRotateX, GGToRadian(pObject->position.vecRotate.x));	// x rotation
		GGMatrixRotationY(&matRotateY, GGToRadian(pObject->position.vecRotate.y));	// y rotation
		GGMatrixRotationZ(&matRotateZ, GGToRadian(pObject->position.vecRotate.z));	// z rotation
		matARotation = matRotateX * matRotateY * matRotateZ;
	}
	if (pObject->position.bApplyPivot)
	{
		matARotation *= pObject->position.matPivot;
	}

	AABB aabb;
	aabb._min.x = pObject->collision.vecMin.x;
	aabb._min.y = pObject->collision.vecMin.y;
	aabb._min.z = pObject->collision.vecMin.z;
	aabb._max.x = pObject->collision.vecMax.x;
	aabb._max.y = pObject->collision.vecMax.y;
	aabb._max.z = pObject->collision.vecMax.z;

	box1.x = aabb._min.x; box1.y = aabb._min.y; box1.z = aabb._min.z;
	GGVec3TransformCoord(&box1, &box1, &matARotation);
	aabb._min.x = box1.x; aabb._min.y = box1.y; aabb._min.z = box1.z;
	box1.x = aabb._max.x; box1.y = aabb._max.y; box1.z = aabb._max.z;
	GGVec3TransformCoord(&box1, &box1, &matARotation);
	aabb._max.x = box1.x; aabb._max.y = box1.y; aabb._max.z = box1.z;
	
	aabb._min.x = (aabb._min.x * pObject->position.vecScale.x) + pObject->position.vecPosition.x;
	aabb._min.y = (aabb._min.y * pObject->position.vecScale.y) + pObject->position.vecPosition.y;
	aabb._min.z = (aabb._min.z * pObject->position.vecScale.z) + pObject->position.vecPosition.z;
	aabb._max.x = (aabb._max.x * pObject->position.vecScale.x) + pObject->position.vecPosition.x;
	aabb._max.y = (aabb._max.y * pObject->position.vecScale.y) + pObject->position.vecPosition.y;
	aabb._max.z = (aabb._max.z * pObject->position.vecScale.z) + pObject->position.vecPosition.z;

	XMFLOAT4X4 hoverBox;
	XMStoreFloat4x4(&hoverBox, aabb.getAsBoxMatrix());
	wiRenderer::DrawBox(hoverBox, color);
}


void WickedCall_DrawObjctBox(sObject* pObject, XMFLOAT4 color, bool bThickLine, bool ForceBox)
{
	if (!pObject) return;

	if(!bUseEditorOutlineSelection())
		ForceBox = true;
	if (!ForceBox || bImGuiInTestGame)
	{
		if (ObjectExist(pObject->dwObjectNumber))
		{
			g_ObjectHighlightList.push_back(pObject->dwObjectNumber);
			if(color.x==1.0 && color.y==0.0 && color.z==0.0)
				WickedCall_SetObjectHighlightRed(pObject, true);
			else
				WickedCall_SetObjectHighlight(pObject, true);
		}
		return;
	}
	
	if (color.w == 0.0) return; //PE: Disable box if no color.

	AABB aabb;
	aabb._min.x = pObject->collision.vecMin.x;
	aabb._min.y = pObject->collision.vecMin.y;
	aabb._min.z = pObject->collision.vecMin.z;
	aabb._max.x = pObject->collision.vecMax.x;
	aabb._max.y = pObject->collision.vecMax.y;
	aabb._max.z = pObject->collision.vecMax.z;

	XMFLOAT4X4 hoverBox;

	XMMATRIX rot;
#ifndef MATCHCLASSICROTATION
	//PE: For some reaon we need ZXY rotation ?
	rot = XMMatrixRotationZ(GGToRadian(pObject->position.vecRotate.z));
	rot = rot * XMMatrixRotationX(GGToRadian(pObject->position.vecRotate.x));
	rot = rot * XMMatrixRotationY(GGToRadian(pObject->position.vecRotate.y));
#else
	rot = XMMatrixRotationX(GGToRadian(pObject->position.vecRotate.x));
	rot = rot * XMMatrixRotationY(GGToRadian(pObject->position.vecRotate.y));
	rot = rot * XMMatrixRotationZ(GGToRadian(pObject->position.vecRotate.z));
#endif

	GGVECTOR3 vObjectCenter = pObject->collision.vecCentre;

	XMFLOAT3 ext = aabb.getHalfWidth();
	XMMATRIX sca = XMMatrixScaling(ext.x*pObject->position.vecScale.x, ext.y*pObject->position.vecScale.y, ext.z*pObject->position.vecScale.z);
	XMMATRIX tra = XMMatrixTranslation(pObject->collision.vecCentre.x*pObject->position.vecScale.x, pObject->collision.vecCentre.y*pObject->position.vecScale.y, pObject->collision.vecCentre.z*pObject->position.vecScale.z) * rot;

	XMStoreFloat4x4(&hoverBox, sca * tra);

	hoverBox._41 += pObject->position.vecPosition.x;
	hoverBox._42 += pObject->position.vecPosition.y;
	hoverBox._43 += pObject->position.vecPosition.z;

	wiRenderer::DrawBox(hoverBox, color);

	if (bThickLine)
	{
		float seperate_line = 0.05; //0.1;
		hoverBox._41 += seperate_line;
		hoverBox._42 += seperate_line;
		hoverBox._43 += seperate_line;
		wiRenderer::DrawBox(hoverBox, color);
		hoverBox._41 -= seperate_line * 2.0;
		hoverBox._42 -= seperate_line * 2.0;
		hoverBox._43 -= seperate_line * 2.0;
		wiRenderer::DrawBox(hoverBox, color);
		hoverBox._42 += seperate_line;
		wiRenderer::DrawBox(hoverBox, color);
		hoverBox._41 += seperate_line * 2.0;
		hoverBox._43 += seperate_line * 2.0;
		wiRenderer::DrawBox(hoverBox, color);
	}

}


void WickedCall_DrawPoint(float fx, float fy, float fz, float size, XMFLOAT4 color, bool bThickLine)
{

	AABB aabb;
	aabb._min.x = fx- size;
	aabb._min.y = fy- size;
	aabb._min.z = fz- size;
	aabb._max.x = fx+ size;
	aabb._max.y = fy+ size;
	aabb._max.z = fz+ size;

	XMFLOAT4X4 hoverBox;

	XMFLOAT3 ext = aabb.getHalfWidth();
	XMMATRIX sca = XMMatrixScaling(ext.x*1.0, ext.y*1.0, ext.z*1.0);
	XMMATRIX tra = XMMatrixTranslation(0.0, 0.0, 0.0);

	XMStoreFloat4x4(&hoverBox, sca * tra);

	hoverBox._41 += fx;
	hoverBox._42 += fy;
	hoverBox._43 += fz;

	wiRenderer::DrawBox(hoverBox, color);

	if (bThickLine)
	{
		float seperate_line = 0.1;
		hoverBox._41 += seperate_line;
		hoverBox._42 += seperate_line;
		hoverBox._43 += seperate_line;
		wiRenderer::DrawBox(hoverBox, color);
		hoverBox._41 -= seperate_line * 2.0;
		hoverBox._42 -= seperate_line * 2.0;
		hoverBox._43 -= seperate_line * 2.0;
		wiRenderer::DrawBox(hoverBox, color);
		hoverBox._42 += seperate_line;
		wiRenderer::DrawBox(hoverBox, color);
		hoverBox._41 += seperate_line * 2.0;
		hoverBox._43 += seperate_line * 2.0;
		wiRenderer::DrawBox(hoverBox, color);
	}

}

void WickedCall_DrawObjctBox_Color(sObject* pObject, float r, float g, float b, float a)
{
	XMFLOAT4 color = { r,g,b,a };
	WickedCall_DrawObjctBox(pObject, color);
}

void WickedCall_RenderEditorFunctions( void )
{
	// if shooter genre mode active, show all logic objects
	extern bool Shooter_Tools_Window;
	if (Shooter_Tools_Window == true)
	{
		// only logic highlights
		Wicked_Highlight_ClearAllObjects();
		Wicked_Highlight_AllLogicObjects();
		return;
	}

	// Remove all highlights
	if (g_ObjectHighlightList.size() > 0)
	{
		for (int i = 0; i < (int)g_ObjectHighlightList.size(); i++)
		{
			int obj = g_ObjectHighlightList[i];
			if (obj > 0)
			{
				if (ObjectExist(obj))
				{
					sObject* pObject = (sObject*)GetObjectsInternalData(obj);
					if (pObject)
						WickedCall_SetObjectHighlight(pObject, false);
				}
			}
		}
		g_ObjectHighlightList.clear();
	}

	// exit early if not in gridedit selection mode, in procedural level creation mode or in test level mode
	if (iGetgrideditselect() != 5)
		return;
	if (bProceduralLevel)
		return;
	if (bImGuiInTestGame)
		return;

	// highlight selected object too
	if (g_selected_pobject) 
	{
		WickedCall_DrawObjctBox(g_selected_pobject, XMFLOAT4(0.25f, 1.0f, 0.25f, 0.5f));
	}

	// highlight editor selection too
	if (g_selected_editor_object) 
	{
		try
		{
			if (ObjectExist(g_selected_editor_objectID))
			{
				int iObjNo = g_selected_editor_object->dwObjectNumber;
				if ((iObjNo > 0 && iObjNo <= 300000) || iObjNo >= ENTITYOBJECTBASE)
				{
					WickedCall_DrawObjctBox(g_selected_editor_object, g_selected_editor_color);
					WickedCall_DrawObjctBox(g_selected_editor_object, g_selected_editor_color, true, true);
				}
			}
		}
		catch(...)
		{
			// error trapping in case object is deleted elsewhere!
			g_selected_editor_object = NULL;
			g_selected_editor_objectID = 0;
		}
	}

	// highlight highlighted object too
	if (g_highlight_pobject) 
	{
		#ifdef ONLY_USE_OUTLINE_HIGHLIGHT
		WickedCall_DrawObjctBox(g_highlight_pobject, XMFLOAT4(1.0f, 0.75f, 0.0f, 0.85f), true, false);
		#else
		WickedCall_DrawObjctBox(g_highlight_pobject, XMFLOAT4(1.0f, 0.75f, 0.0f, 0.85f), true, true);
		#endif
	}

	// process highlights for rubber banded objects, selections and locked objects
	Wicked_Highlight_Rubberband();
	Wicked_Highlight_Selection();
	Wicked_Highlight_LockedList();
}

void Wicked_Update_Shadows(void *voidvisual);
uint64_t WickedCall_AddLight(int iLightType)
{
	Entity light = wiScene::GetScene ( ).Entity_CreateLight ( "light", XMFLOAT3 ( 0, 0, 0 ), XMFLOAT3 ( 1, 1, 1 ), 30, 500 );
	LightComponent* lightComponent = wiScene::GetScene ( ).lights.GetComponent ( light );
	lightComponent->_flags = 0;
	lightComponent->SetType ( (wiScene::LightComponent::LightType)iLightType );
	Wicked_Update_Shadows(NULL);
	return light;
}

void WickedCall_DeleteLight(uint64_t wickedlightindex)
{
	wiScene::GetScene().Entity_Remove(wickedlightindex);
	//PE: When creating light also update probes.
	WickedCall_UpdateProbes();

	
}

//PE: Calculate needed light textures.
int WickedCall_Get2DShadowLights(void)
{
	wiScene::Scene* pScene = &wiScene::GetScene();
	int lights = pScene->lights.GetCount();
	int shadows = 0;
	for (int i = 0; i < lights; i++)
	{
		if (pScene->lights[i].GetType() == ENTITY_TYPE_SPOTLIGHT)
		{
			if (pScene->lights[i].IsCastingShadow()) shadows++;
		}
	}
	return(shadows);
}

int WickedCall_GetCubeShadowLights(bool bDebug)
{
	wiScene::Scene* pScene = &wiScene::GetScene();
	int lights = pScene->lights.GetCount();
	int shadows = 0;
	for (int i = 0; i < lights; i++)
	{
		if (pScene->lights[i].GetType() == ENTITY_TYPE_POINTLIGHT)
		{
			if (pScene->lights[i].IsCastingShadow())
			{
				shadows++;
				if (bDebug)
				{
					XMFLOAT4X4 hoverBox;
					AABB aabb = pScene->aabb_lights[i];
					XMStoreFloat4x4(&hoverBox, aabb.getAsBoxMatrix());
					XMFLOAT4 color = { 1,0,0,1 };
					wiRenderer::DrawBox(hoverBox, color);
				}
			}
		}
	}
	return(shadows);
}

int WickedCall_GetSpotShadowLights(bool bDebug)
{
	wiScene::Scene* pScene = &wiScene::GetScene();
	int lights = pScene->lights.GetCount();
	int shadows = 0;
	for (int i = 0; i < lights; i++)
	{
		if (pScene->lights[i].GetType() == ENTITY_TYPE_SPOTLIGHT)
		{
			if (pScene->lights[i].IsCastingShadow())
			{
				shadows++;
				if (bDebug)
				{
					XMFLOAT4X4 hoverBox;
					AABB aabb = pScene->aabb_lights[i];
					XMStoreFloat4x4(&hoverBox, aabb.getAsBoxMatrix());
					XMFLOAT4 color = { 1,0,0,1 };
					wiRenderer::DrawBox(hoverBox, color);
				}
			}
		}
	}
	return(shadows);
}


// a spot's inner cone: this Wicked's spots have none (each fades from its middle to the edge of its cone)
void WickedCall_SetLightInnerCone(uint64_t wickedlightindex, float fInnerDegrees)
{
}

void WickedCall_UpdateLight(uint64_t wickedlightindex, float fX, float fY, float fZ, float fAX, float fAY, float fAZ, float fRange, float fSpotRadius, int iColR, int iColG, int iColB, bool bCastShadow)
{
	bool bLightScapeHasChangedEnoughForEnvProbeUpdate = false;

	LightComponent* lightComponent = wiScene::GetScene ( ).lights.GetComponent ( wickedlightindex );
	lightComponent->SetCastShadow ( bCastShadow );
	lightComponent->fov = GGToRadian(fSpotRadius);
	lightComponent->color = XMFLOAT3((float)iColR / 255.0f, (float)iColG / 255.0f, (float)iColB / 255.0f);

	// for now, only change env probe if light on/off
	TransformComponent* transformLight = wiScene::GetScene ().transforms.GetComponent (wickedlightindex);
	const XMFLOAT3 oldLitPos = transformLight->translation_local; // GG: where it shone, for a switch off
	const float fOldLitRange = lightComponent->range_local;
	bool bDetectOnOffNotRangeChange = false;
	if (lightComponent->range_local != fRange)
	{
		if (lightComponent->range_local > 1 && fRange <= 1) bDetectOnOffNotRangeChange = true;
		if (lightComponent->range_local <= 1 && fRange > 1) bDetectOnOffNotRangeChange = true;
		lightComponent->range_local = fRange;
	}
	float fCurrentX = transformLight->GetPosition().x;
	if (fCurrentX <= -999999.0 && fX > -999999.0) bDetectOnOffNotRangeChange = true;
	if (fCurrentX > -999999.0 && fX <= -999999.0) bDetectOnOffNotRangeChange = true;
	if (bDetectOnOffNotRangeChange == true)
	{
		// GG: only the live probes the light can show in are captured again (GGTerrain_QueueEnvProbesForLight), from where
		// it shines when on (now, or before it went off). One farther from the camera than its reach (its own
		// SetLightMaxDistanceFor, else SetLightMaxDistance) is in no capture, as a capture is lit by the frame's
		// visible lights, so it queues none
		const bool bOnNow = fX > -999999.0f && fRange > 1.0f;
		const XMFLOAT3 lit = bOnNow ? XMFLOAT3(fX, fY, fZ) : oldLitPos;
		const float fLitRange = bOnNow ? fRange : fOldLitRange;
		const float fReach = lightComponent->gg_maxDistance > 0.0f ? lightComponent->gg_maxDistance : g_fLightMaxDistance;
		const XMFLOAT3 eye = wiScene::GetCamera().Eye;
		const float ex = lit.x - eye.x, ey = lit.y - eye.y, ez = lit.z - eye.z;
		const bool bOutOfReach = fReach > 0.0f && sqrtf(ex * ex + ey * ey + ez * ez) > fReach + fLitRange;
		GGTerrain::g_iLightProbeSwitchCounts[0]++;
		if (bOutOfReach) GGTerrain::g_iLightProbeSwitchCounts[1]++;
		if (!bOutOfReach && GGTerrain::GGTerrain_QueueEnvProbesForLight(lit.x, lit.y, lit.z, fLitRange))
			bLightScapeHasChangedEnoughForEnvProbeUpdate = true;
	}

	transformLight->ClearTransform();
	transformLight->Translate(XMFLOAT3(fX, fY, fZ));

	if (lightComponent->GetType() == LightComponent::SPOT)
	{
		// fAX, fAY, fAZ is a directional normal pointing in direction of spot light
		XMMATRIX rot;
		rot = XMMatrixRotationX(GGToRadian(fAX-90.0)); //Match the spot light object.
		rot = rot * XMMatrixRotationY(GGToRadian(fAY));
		rot = rot * XMMatrixRotationZ(GGToRadian(fAZ));
		XMVECTOR S;
		XMVECTOR R;
		XMVECTOR T;
		XMMatrixDecompose(&S, &R, &T, rot);
		transformLight->Rotate(R);
	}
	transformLight->SetDirty();

	// when light-scape changes, refresh env probes (performance hit here)
	if (bLightScapeHasChangedEnoughForEnvProbeUpdate == true)
	{
		extern bool g_bLightProbeInstantChange;
		g_bLightProbeInstantChange = true;
	}
}

// GG: a light's own reach from the camera (SetLightMaxDistanceFor); 0 takes the global SetLightMaxDistance
void WickedCall_SetLightMaxDistance(uint64_t wickedlightindex, float fDistance)
{
	if (wickedlightindex == 0) return;
	LightComponent* lightComponent = wiScene::GetScene().lights.GetComponent(wickedlightindex);
	if (lightComponent) lightComponent->gg_maxDistance = fDistance;
}

void WickedCall_UpdateProbes(void)
{
	GGTerrain::ggterrain_extra_params.bUpdateProbes = true;
}

void WickedCall_EnableCameraLight(bool On)
{
	if (On)
	{
		if (!g_entityCameraLight)
		{
			g_entityCameraLight = WickedCall_AddLight(2);
			g_entityCameraLight = wiScene::GetScene().Entity_CreateLight("cameraLight", XMFLOAT3(0, 0, 0), XMFLOAT3(1, 1, 1), 8, 2900);
			LightComponent* lightCamera = wiScene::GetScene().lights.GetComponent(g_entityCameraLight);
			lightCamera->SetCastShadow(false); //PE: No need for shadows its a editor light.
			lightCamera->color = XMFLOAT3(0.65, 0.65, 0.65); //PE: Dont make it to bright.
		}
	}
	else {
		if (g_entityCameraLight)
		{
			WickedCall_DeleteLight(g_entityCameraLight);
			g_entityCameraLight = NULL;
		}
	}
}

void WickedCall_EnableThumbLight(bool On)
{
	if (On)
	{
		if (!g_entityThumbLight)
		{
			//g_entityThumbLight = WickedCall_AddLight(2);
			g_entityThumbLight = wiScene::GetScene().Entity_CreateLight("thumbLight", XMFLOAT3(0, 0, 0), XMFLOAT3(1, 1, 1), 8, 2900);
			LightComponent* lightCamera = wiScene::GetScene().lights.GetComponent(g_entityThumbLight);
			lightCamera->SetCastShadow(false); //PE: No need for shadows its a editor light.
			lightCamera->color = XMFLOAT3(0.65, 0.65, 0.65); //PE: Dont make it to bright.
			g_bLightShaftState = GetLightShaftState();
			g_bLensFlareState = GetLensFlareState();
		}
		if (!g_entityThumbLight2)
		{
			g_entityThumbLight2 = wiScene::GetScene().Entity_CreateLight("thumbLight2", XMFLOAT3(0, 0, 0), XMFLOAT3(1, 1, 1), 8, 2900);
			LightComponent* lightCamera = wiScene::GetScene().lights.GetComponent(g_entityThumbLight2);
			lightCamera->SetCastShadow(false); //PE: No need for shadows its a editor light.
			lightCamera->color = XMFLOAT3(0.65, 0.65, 0.65); //PE: Dont make it to bright.
			g_bLightShaftState = GetLightShaftState();
			g_bLensFlareState = GetLensFlareState();
		}
		SetLightShaftState(false);
		SetLensFlareState(false);
	}
	else 
	{
		if (g_entityThumbLight)
		{
			WickedCall_DeleteLight(g_entityThumbLight);
			g_entityThumbLight = NULL;
		}
		if (g_entityThumbLight2)
		{
			WickedCall_DeleteLight(g_entityThumbLight2);
			g_entityThumbLight2 = NULL;
		}
		SetLightShaftState(g_bLightShaftState);
		SetLensFlareState(g_bLensFlareState);
	}
}

void WickedCall_SetEditorCameraLight(bool bSwitchOn)
{
	LightComponent* lightCamera = wiScene::GetScene ( ).lights.GetComponent ( g_entityCameraLight );
	if (lightCamera)
	{
		if (bSwitchOn == true)
			lightCamera->color = XMFLOAT3(1, 1, 1);
		else
			lightCamera->color = XMFLOAT3(0, 0, 0);
	}
}

void WickedCall_SetSpriteBoundBox(bool bShow,float fX1, float fY1,float fX2, float fY2)
{
	//PE: Wicked sprite do not support DPI and placement is wrong. like if you set windows DPI to 150%.
	//PE: Use imgui to draw it.
	void DrawRubberBand(float fx, float fy, float fx2, float fy2);
	if (bShow == true)
	{
		float fMouseCenterOffset = 6.0f;
		fX1 -= fMouseCenterOffset;
		fY1 -= fMouseCenterOffset;
		fX2 -= fMouseCenterOffset;
		fY2 -= fMouseCenterOffset;
		DrawRubberBand(fX1, fY1, fX2, fY2);
	}
}

void WickedCall_SetSunDirection(float fAx, float fAy, float fAz)
{
	TransformComponent* transformSunLight = wiScene::GetScene().transforms.GetComponent(g_entitySunLight);
	transformSunLight->ClearTransform();
	XMFLOAT3 rotationinrads;
	rotationinrads.x = fAx * (3.141592654f / 180.0f);
	rotationinrads.y = fAy * (3.141592654f / 180.0f);
	rotationinrads.z = fAz * (3.141592654f / 180.0f);
	transformSunLight->RotateRollPitchYaw(rotationinrads);
}

// the sun's shadows from angles of their own (as WickedCall_SetSunDirection takes them, the same rotation made the same
// way), or with bSet false from the sun's again
void WickedCall_SetSunShadowDirection(bool bSet, float fAx, float fAy, float fAz)
{
	TransformComponent rotation;
	if (bSet) rotation.RotateRollPitchYaw(XMFLOAT3(fAx * (3.141592654f / 180.0f), fAy * (3.141592654f / 180.0f), fAz * (3.141592654f / 180.0f)));
	wiRenderer::SetSunShadowRotation(bSet, rotation.rotation_local);
}

void WickedCall_SetSunColors(float fRed, float fGreen, float fBlue,float fEnergy,float fFov, float fShadowBias)
{
	LightComponent* lightSun = wiScene::GetScene().lights.GetComponent(g_entitySunLight);
	lightSun->color.x = fRed;
	lightSun->color.y = fGreen;
	lightSun->color.z = fBlue;
	lightSun->energy = fEnergy;
	lightSun->fov = fFov;
}

// GG: the sun's disc alone: its brightness against the sun's light (1 as it was) and a tint over the sun's colour, 0-1 a
// channel; the sun's light, the sky and the probes stay as they are (skyAtmosphere.hlsli GetSunLuminance)
void WickedCall_SetSunDisc(float fGain, float fRed, float fGreen, float fBlue)
{
	wiRenderer::SetSunDisc(fGain, fRed, fGreen, fBlue);
}
#include "master.h"

void WickedCall_SetVisualizerEnabled(bool bVisualizer)
{
	LightComponent* lightSun = wiScene::GetScene().lights.GetComponent(g_entitySunLight);
	lightSun->SetVisualizerEnabled(bVisualizer);

}

void WickedCall_SunSetVolumetricsEnabled(bool bVolumetrics)
{
	LightComponent* lightSun = wiScene::GetScene().lights.GetComponent(g_entitySunLight);
	lightSun->SetVolumetricsEnabled(bVolumetrics);
}

void WickedCall_SunSetSetStatic(bool bSetStatic)
{
	LightComponent* lightSun = wiScene::GetScene().lights.GetComponent(g_entitySunLight);
	lightSun->SetStatic(bSetStatic);
}
void WickedCall_SunSetRange(float fRange)
{
	LightComponent* lightSun = wiScene::GetScene().lights.GetComponent(g_entitySunLight);
	lightSun->range_global = fRange;
}

void WickedCall_SetTextureName(int obj, char *texturename)
{
	sObject* GetObjectData(int iID);
	sObject* pObject = GetObjectData(obj);
	if (pObject)
	{
		for (int iMeshIndex = 0; iMeshIndex < pObject->iMeshCount; iMeshIndex++)
		{
			sMesh* pMesh = pObject->ppMeshList[iMeshIndex];
			if (pMesh && pMesh->pTextures)
			{
				strcpy(pMesh->pTextures[0].pName, texturename);
			}
		}
	}
}


void WickedCall_DrawImguiNow(void)
{
	void ImGuiHook_RenderCall(void* ctxptr);
	void ImGuiHook_RenderCall_Direct(void* ctxptr, void* d3dptr);
	extern LPGGDEVICE				m_pD3D;
	extern LPGGIMMEDIATECONTEXT		m_pImmediateContext;
	ImGuiHook_RenderCall_Direct((void*)m_pImmediateContext, (void*)m_pD3D);
}

//PE: Changing the far plane in indoor levels can really boost the FPS.
void WickedCall_SetCameraFarPlanes(float farplane)
{
	float fNear = wiScene::GetCamera().zNearP;
	float fFar = farplane;
	float fCameraFov = wiScene::GetCamera().fov;
	wiScene::GetCamera().CreatePerspective((float)master.masterrenderer.GetLogicalWidth(), (float)master.masterrenderer.GetLogicalHeight(), fNear, fFar, fCameraFov);
}

void WickedCall_SetCameraFOV ( float fFOV )
{
	// from wicked camera
	float fNear = wiScene::GetCamera().zNearP;
	float fFar = wiScene::GetCamera().zFarP;

	// directly set camera FOV (ingame weapon FOV changes)
	float fCameraFov;
	extern bool bImGuiInTestGame;
	float fUsedFOV = fFOV;
	if (bImGuiInTestGame == false) fUsedFOV = 45;
	if (bImGuiInTestGame == true)
	{
		// when in game, weapon FOV correction
		fCameraFov = GGToRadian(fUsedFOV); // Oops - backwards logic, lower FOV needs lower angle passed in
	}
	else
	{
		// keep consistency with editor, even though reversed
		fCameraFov = XM_PI / (fUsedFOV / 15.0f); //Fit GG settings.
	}
	wiScene::GetCamera().CreatePerspective((float)master.masterrenderer.GetLogicalWidth(), (float)master.masterrenderer.GetLogicalHeight(), fNear, fFar, fCameraFov);
}

int WickedCall_GetSkinable(void)
{
	int iSkinable = 0;
	wiScene::Scene* pScene = &wiScene::GetScene();
	for (size_t i = 0; i < pScene->meshes.GetCount(); ++i)
	{
		Entity entity = pScene->meshes.GetEntity(i);
		wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(entity);
		//MeshComponent * mesh = pScene->meshes[i];
		if (mesh)
		{
			if (mesh->IsSkinned() && pScene->armatures.Contains(mesh->armatureID))
			{
				iSkinable++;
			}
		}
	}
	return(iSkinable);
}

int WickedCall_GetSkinableVisible(void)
{
	int iSkinable = 0;
	wiScene::Scene* pScene = &wiScene::GetScene();
	for (size_t i = 0; i < pScene->meshes.GetCount(); ++i)
	{
		Entity entity = pScene->meshes.GetEntity(i);
		wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(entity);
		//MeshComponent * mesh = pScene->meshes[i];
		if (mesh)
		{
			if (mesh->IsRenderable() && mesh->IsSkinned() && pScene->armatures.Contains(mesh->armatureID))
			{
				iSkinable++;
			}
		}
	}
	return(iSkinable);
}

void WickedCall_SetShadowRange(float ShadowFar)
{
	fWickedCallShadowFarPlane = ShadowFar;
}


bool bCubesVisible = false; //PE: Default off.
void WickedCall_DisplayCubes(bool Visible)
{
	if (Visible) {
		bCubesVisible = Visible;
		return;
	}
	if (bCubesVisible && !Visible)
	{
		bCubesVisible = Visible;
		void set_terrain_sculpt_mode(int mode);
		void set_terrain_edit_mode(int mode);
		void clear_highlighted_tree(void);
		int get_terrain_sculpt_mode(void);
		extern int iLastTerrainSculptMode;
		if(iLastTerrainSculptMode == -1)
			iLastTerrainSculptMode = get_terrain_sculpt_mode();
		set_terrain_sculpt_mode(0); // GGTERRAIN_SCULPT_NONE; Disable terrain sculpt circle.
		set_terrain_edit_mode(0); // GGTERRAIN_EDIT_NONE; Disable terrain paint circle.
		clear_highlighted_tree();

		//PE: Not sure if we are going to use the below for grass ? so keep it here.

		Scene& scene = wiScene::GetScene();
		for (unsigned int i = 0; i < 32; i++)
		{
			Entity entity;
			TransformComponent* transform = NULL;

			entity = scene.Entity_FindByName("CubeDisplay_" + std::to_string(i));
			if (entity)
			{
				transform = scene.transforms.GetComponent(entity);
				if (transform)
				{
					transform->ClearTransform();
					transform->Translate(XMFLOAT3(-100000, -100000, -100000));
				}
			}
		}
	}
}

void WickedCall_CreateReflectionProbe(float x, float y, float z,char *name,float size)
{
	// no code was here, can we delete all calls to this function ?
}

void WickedCall_MoveReflectionProbe(float x, float y, float z, char *name, float size)
{
	// no code was here, can we delete all calls to this function ?
}

void WickedCall_DeleteReflectionProbe(char *name)
{
	// no code was here, can we delete all calls to this function ?
}

//PE: Capsule need more work. just some test code.
void WickedCall_DrawObjctCapsule(sObject* pObject, XMFLOAT4 color)
{
	if (!pObject) return;

	AABB aabb;
	aabb._min.x = pObject->collision.vecMin.x;
	aabb._min.y = pObject->collision.vecMin.y;
	aabb._min.z = pObject->collision.vecMin.z;
	aabb._max.x = pObject->collision.vecMax.x;
	aabb._max.y = pObject->collision.vecMax.y;
	aabb._max.z = pObject->collision.vecMax.z;

	XMFLOAT4X4 hoverBox;

	XMMATRIX rot;
#ifndef MATCHCLASSICROTATION
	//PE: For some reaon we need ZXY rotation ?
	rot = XMMatrixRotationZ(GGToRadian(pObject->position.vecRotate.z));
	rot = rot * XMMatrixRotationX(GGToRadian(pObject->position.vecRotate.x));
	rot = rot * XMMatrixRotationY(GGToRadian(pObject->position.vecRotate.y));
#else
	rot = XMMatrixRotationX(GGToRadian(pObject->position.vecRotate.x));
	rot = rot * XMMatrixRotationY(GGToRadian(pObject->position.vecRotate.y));
	rot = rot * XMMatrixRotationZ(GGToRadian(pObject->position.vecRotate.z));
#endif
	GGVECTOR3 vObjectCenter = pObject->collision.vecCentre;

	XMFLOAT3 ext = aabb.getHalfWidth();
	XMMATRIX sca = XMMatrixScaling(ext.x*pObject->position.vecScale.x, ext.y*pObject->position.vecScale.y, ext.z*pObject->position.vecScale.z);
	XMMATRIX tra = XMMatrixTranslation(pObject->collision.vecCentre.x*pObject->position.vecScale.x, pObject->collision.vecCentre.y*pObject->position.vecScale.y, pObject->collision.vecCentre.z*pObject->position.vecScale.z) * rot;

	XMStoreFloat4x4(&hoverBox, sca * tra);
	XMFLOAT3 pos = XMFLOAT3(pObject->position.vecPosition.x, pObject->position.vecPosition.y, pObject->position.vecPosition.z);
	XMFLOAT3 tip = pos;
	//tip.x += 10.0f;
	tip.y += 1.0f;
	//tip.z += 10.0f;

	CAPSULE capsule = CAPSULE(pos, tip, 40.0f);
	wiRenderer::DrawCapsule(capsule, XMFLOAT4(1.0f, 1.0f, 1.0f, 1.0f) );
}
void CapsuleTest(void)
{
	if (g_selected_editor_object)
	{
		if (ObjectExist(g_selected_editor_objectID) == 1)
		{
			WickedCall_DrawObjctCapsule(g_selected_editor_object, g_selected_editor_color);
		}
	}
}

void WickedCall_SetLDSSkinningEnabled(bool enabled)
{
	wiRenderer::SetLDSSkinningEnabled(enabled);
}

void WickedCall_SetLightShaftParameters(float density, float weight, float decay, float exposure)
{
	//LB: master.masterrenderer.setLightShaftValues(density, weight, decay, exposure);
}

void WickedCall_GetLightShaftParameters(float& density, float& weight, float& decay, float& exposure)
{
	//LB: density = master.masterrenderer.GetLightShaftDensity();
	//LB: weight = master.masterrenderer.GetLightShaftWeight();
	//LB: decay = master.masterrenderer.GetLightShaftDecay();
	//LB: exposure = master.masterrenderer.GetLightShaftExposure();
}


constexpr DXGI_FORMAT _ConvertFormat(FORMAT value)
{
	switch (value)
	{
	case FORMAT_UNKNOWN:
		return DXGI_FORMAT_UNKNOWN;
		break;
	case FORMAT_R32G32B32A32_FLOAT:
		return DXGI_FORMAT_R32G32B32A32_FLOAT;
		break;
	case FORMAT_R32G32B32A32_UINT:
		return DXGI_FORMAT_R32G32B32A32_UINT;
		break;
	case FORMAT_R32G32B32A32_SINT:
		return DXGI_FORMAT_R32G32B32A32_SINT;
		break;
	case FORMAT_R32G32B32_FLOAT:
		return DXGI_FORMAT_R32G32B32_FLOAT;
		break;
	case FORMAT_R32G32B32_UINT:
		return DXGI_FORMAT_R32G32B32_UINT;
		break;
	case FORMAT_R32G32B32_SINT:
		return DXGI_FORMAT_R32G32B32_SINT;
		break;
	case FORMAT_R16G16B16A16_FLOAT:
		return DXGI_FORMAT_R16G16B16A16_FLOAT;
		break;
	case FORMAT_R16G16B16A16_UNORM:
		return DXGI_FORMAT_R16G16B16A16_UNORM;
		break;
	case FORMAT_R16G16B16A16_UINT:
		return DXGI_FORMAT_R16G16B16A16_UINT;
		break;
	case FORMAT_R16G16B16A16_SNORM:
		return DXGI_FORMAT_R16G16B16A16_SNORM;
		break;
	case FORMAT_R16G16B16A16_SINT:
		return DXGI_FORMAT_R16G16B16A16_SINT;
		break;
	case FORMAT_R32G32_FLOAT:
		return DXGI_FORMAT_R32G32_FLOAT;
		break;
	case FORMAT_R32G32_UINT:
		return DXGI_FORMAT_R32G32_UINT;
		break;
	case FORMAT_R32G32_SINT:
		return DXGI_FORMAT_R32G32_SINT;
		break;
	case FORMAT_R32G8X24_TYPELESS:
		return DXGI_FORMAT_R32G8X24_TYPELESS;
		break;
	case FORMAT_D32_FLOAT_S8X24_UINT:
		return DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
		break;
	case FORMAT_R10G10B10A2_UNORM:
		return DXGI_FORMAT_R10G10B10A2_UNORM;
		break;
	case FORMAT_R10G10B10A2_UINT:
		return DXGI_FORMAT_R10G10B10A2_UINT;
		break;
	case FORMAT_R11G11B10_FLOAT:
		return DXGI_FORMAT_R11G11B10_FLOAT;
		break;
	case FORMAT_R8G8B8A8_UNORM:
		return DXGI_FORMAT_R8G8B8A8_UNORM;
		break;
	case FORMAT_R8G8B8A8_UNORM_SRGB:
		return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
		break;
	case FORMAT_R8G8B8A8_UINT:
		return DXGI_FORMAT_R8G8B8A8_UINT;
		break;
	case FORMAT_R8G8B8A8_SNORM:
		return DXGI_FORMAT_R8G8B8A8_SNORM;
		break;
	case FORMAT_R8G8B8A8_SINT:
		return DXGI_FORMAT_R8G8B8A8_SINT;
		break;
	case FORMAT_R16G16_FLOAT:
		return DXGI_FORMAT_R16G16_FLOAT;
		break;
	case FORMAT_R16G16_UNORM:
		return DXGI_FORMAT_R16G16_UNORM;
		break;
	case FORMAT_R16G16_UINT:
		return DXGI_FORMAT_R16G16_UINT;
		break;
	case FORMAT_R16G16_SNORM:
		return DXGI_FORMAT_R16G16_SNORM;
		break;
	case FORMAT_R16G16_SINT:
		return DXGI_FORMAT_R16G16_SINT;
		break;
	case FORMAT_R32_TYPELESS:
		return DXGI_FORMAT_R32_TYPELESS;
		break;
	case FORMAT_D32_FLOAT:
		return DXGI_FORMAT_D32_FLOAT;
		break;
	case FORMAT_R32_FLOAT:
		return DXGI_FORMAT_R32_FLOAT;
		break;
	case FORMAT_R32_UINT:
		return DXGI_FORMAT_R32_UINT;
		break;
	case FORMAT_R32_SINT:
		return DXGI_FORMAT_R32_SINT;
		break;
	case FORMAT_R24G8_TYPELESS:
		return DXGI_FORMAT_R24G8_TYPELESS;
		break;
	case FORMAT_D24_UNORM_S8_UINT:
		return DXGI_FORMAT_D24_UNORM_S8_UINT;
		break;
	case FORMAT_R8G8_UNORM:
		return DXGI_FORMAT_R8G8_UNORM;
		break;
	case FORMAT_R8G8_UINT:
		return DXGI_FORMAT_R8G8_UINT;
		break;
	case FORMAT_R8G8_SNORM:
		return DXGI_FORMAT_R8G8_SNORM;
		break;
	case FORMAT_R8G8_SINT:
		return DXGI_FORMAT_R8G8_SINT;
		break;
	case FORMAT_R16_TYPELESS:
		return DXGI_FORMAT_R16_TYPELESS;
		break;
	case FORMAT_R16_FLOAT:
		return DXGI_FORMAT_R16_FLOAT;
		break;
	case FORMAT_D16_UNORM:
		return DXGI_FORMAT_D16_UNORM;
		break;
	case FORMAT_R16_UNORM:
		return DXGI_FORMAT_R16_UNORM;
		break;
	case FORMAT_R16_UINT:
		return DXGI_FORMAT_R16_UINT;
		break;
	case FORMAT_R16_SNORM:
		return DXGI_FORMAT_R16_SNORM;
		break;
	case FORMAT_R16_SINT:
		return DXGI_FORMAT_R16_SINT;
		break;
	case FORMAT_R8_UNORM:
		return DXGI_FORMAT_R8_UNORM;
		break;
	case FORMAT_R8_UINT:
		return DXGI_FORMAT_R8_UINT;
		break;
	case FORMAT_R8_SNORM:
		return DXGI_FORMAT_R8_SNORM;
		break;
	case FORMAT_R8_SINT:
		return DXGI_FORMAT_R8_SINT;
		break;
	case FORMAT_BC1_UNORM:
		return DXGI_FORMAT_BC1_UNORM;
		break;
	case FORMAT_BC1_UNORM_SRGB:
		return DXGI_FORMAT_BC1_UNORM_SRGB;
		break;
	case FORMAT_BC2_UNORM:
		return DXGI_FORMAT_BC2_UNORM;
		break;
	case FORMAT_BC2_UNORM_SRGB:
		return DXGI_FORMAT_BC2_UNORM_SRGB;
		break;
	case FORMAT_BC3_UNORM:
		return DXGI_FORMAT_BC3_UNORM;
		break;
	case FORMAT_BC3_UNORM_SRGB:
		return DXGI_FORMAT_BC3_UNORM_SRGB;
		break;
	case FORMAT_BC4_UNORM:
		return DXGI_FORMAT_BC4_UNORM;
		break;
	case FORMAT_BC4_SNORM:
		return DXGI_FORMAT_BC4_SNORM;
		break;
	case FORMAT_BC5_UNORM:
		return DXGI_FORMAT_BC5_UNORM;
		break;
	case FORMAT_BC5_SNORM:
		return DXGI_FORMAT_BC5_SNORM;
		break;
	case FORMAT_B8G8R8A8_UNORM:
		return DXGI_FORMAT_B8G8R8A8_UNORM;
		break;
	case FORMAT_B8G8R8A8_UNORM_SRGB:
		return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
		break;
	case FORMAT_BC6H_UF16:
		return DXGI_FORMAT_BC6H_UF16;
		break;
	case FORMAT_BC6H_SF16:
		return DXGI_FORMAT_BC6H_SF16;
		break;
	case FORMAT_BC7_UNORM:
		return DXGI_FORMAT_BC7_UNORM;
		break;
	case FORMAT_BC7_UNORM_SRGB:
		return DXGI_FORMAT_BC7_UNORM_SRGB;
		break;
	}
	return DXGI_FORMAT_UNKNOWN;
}

void Wicked_Memory_Use_Textures(void)
{
	void timestampactivity(int i, char* desc_s);
	char timestampMsg[1024];
	sprintf(timestampMsg, "WICKED TEXTURES:");
	timestampactivity(0, timestampMsg);

	//PE: Displaying everything directly is way better.
	wiScene::Scene* pScene = &wiScene::GetScene();
	long usedsize = 0;
	long usedFilesize = 0;
	auto size = pScene->materials.GetCount();
	std::vector<void*> already_registred; //PE: We reuse textures, so ignore when reused.
	for (int i = 0; i < size; i++)
	{
		for (int a = 0; a < 13; a++) //TEXTURESLOT_COUNT = 13
		{
			if (!pScene->materials[i].textures[a].name.empty())
			{
				std::shared_ptr<wiResource> image = pScene->materials[i].textures[a].resource;
				if (image)
				{
					auto filedata = image->filedata.data();
					auto filesize = image->filedata.size();

					void *pmat = (void *)pScene->materials[i].textures[a].GetGPUResource();
					ID3D11ShaderResourceView* lpTexture = (ID3D11ShaderResourceView*)wiRenderer::GetDevice()->MaterialGetSRV((void*)pmat);
					bool bAlreadyDisplayed = false;
					for(int b=0;b< already_registred.size();b++)
						if (already_registred[b] == (void*)lpTexture) { bAlreadyDisplayed = true; break; }
					if (!bAlreadyDisplayed)
					{
						already_registred.push_back((void*)lpTexture);

						wiGraphics::Texture texture = image->texture;
						auto Height = texture.desc.Height;
						auto Width = texture.desc.Width;
						auto Format = texture.desc.Format;
						TextureDesc imgdesc = texture.GetDesc();
						DXGI_FORMAT DxgiFormat = _ConvertFormat(Format);

						int getBitsPerPixel(int fmt);
						float bperpixel = 32;
						if (DxgiFormat != DXGI_FORMAT_UNKNOWN)
						{
							bperpixel = (float)getBitsPerPixel(DxgiFormat) / 8;
							if (bperpixel == 0.5) {
								bperpixel -= 0.125; // remove alpha count from BC1
							}
						}
						int addmipmapssize;

						if (imgdesc.MipLevels > 1) {
							addmipmapssize = (int)((float)(Width*Height) * bperpixel) / 1024 * imgdesc.ArraySize - 1; // Full mipmaps always give size -1.
							if (addmipmapssize <= 0) addmipmapssize = 0;
						}
						else {
							addmipmapssize = 0;
						}

						usedFilesize += filesize;
						usedsize += ((int)(((float)(Width*Height) * bperpixel) / 1024) * imgdesc.ArraySize) + addmipmapssize;

						std::string getImageformat(int fmt);
						sprintf(timestampMsg, "WList%d: (%ld,%ld) (%ld kb.+ mipm %ld kb.) filesize %ldkb mipmaps %d array %d format %s \"%s\" (*%ld)", i, Width, Height, (int)((float)(Width*Height) * bperpixel) / 1024 * imgdesc.ArraySize, addmipmapssize, (long)filesize / 1024.0, imgdesc.MipLevels, imgdesc.ArraySize, getImageformat(DxgiFormat).c_str(), pScene->materials[i].textures[a].name.c_str(), lpTexture);
						timestampactivity(0, timestampMsg);
					}
				}
			}
		}
	}
	sprintf(timestampMsg, "Total WICKED texture mem used: %ld (%.2fmb) (%.2fgb)", usedsize, (float)usedsize / 1024.0, (float)usedsize / 1024.0 / 1024.0);
	timestampactivity(0, timestampMsg);
	sprintf(timestampMsg, "Total WICKED filedata allocated used: %ld (%.2fmb) (%.2fgb)", usedFilesize, (float)usedFilesize / 1024.0, (float)usedFilesize / 1024.0 / 1024.0);
	timestampactivity(0, timestampMsg);
	sprintf(timestampMsg, "Total: %ld (%.2fmb) (%.2fgb)", usedsize+usedFilesize, (float)(usedsize+usedFilesize) / 1024.0, (float)(usedsize+usedFilesize) / 1024.0 / 1024.0);
	timestampactivity(0, timestampMsg);


}

void WickedCall_SetRenderTargetMouseFocus(bool focus)
{
	bRenderTargetHasFocus = focus;
}



void WickedCall_UpdateWaterColor(float red, float green, float blue)
{
	wiScene::WeatherComponent* weather = wiScene::GetScene().weathers.GetComponent(g_weatherEntityID);
	if (weather)
	{
		XMFLOAT4 oldColor = weather->oceanParameters.waterColor;
		XMFLOAT4 waterColor = XMFLOAT4(red / 255.0f, green / 255.0f, blue / 255.0f, oldColor.w);
		weather->oceanParameters.waterColor = waterColor;
	}
}


// water fog decides how far into the water you can see (the ocean shader ignores the water colour's alpha)
void WickedCall_UpdateWaterFog(float fMinDist, float fMaxDist, float fMinAmount)
{
	wiScene::WeatherComponent* weather = wiScene::GetScene().weathers.GetComponent(g_weatherEntityID);
	if (weather)
	{
		weather->oceanParameters.fogMinDist = fMinDist;
		weather->oceanParameters.fogMaxDist = fMaxDist;
		weather->oceanParameters.fogMinAmount = fMinAmount;
	}
}

static const char* g_pWickedCallProbeNames[WICKEDCALL_PROBE_COUNT] = { "pick", "pick layers", "pick wicked", "pick lookup", "decal create", "decal fade",
	"thread pick", "thread frame", "texture load", "object add", "gpu create", "gpu map", "present",
	"profiler queries", "profiler lock", "profiler hold", "gpu shader", "frame phase", "job stall" };
static double g_dWickedCallProbeFrame[WICKEDCALL_PROBE_COUNT] = {};
static int g_iWickedCallProbeFrameCalls[WICKEDCALL_PROBE_COUNT] = {};
static double g_dWickedCallProbeFrameLongest[WICKEDCALL_PROBE_COUNT] = {};
static float g_fWickedCallProbeMilliseconds[WICKEDCALL_PROBE_COUNT][20] = {};
static float g_fWickedCallProbeCalls[WICKEDCALL_PROBE_COUNT][20] = {};
static float g_fWickedCallProbeLongest[WICKEDCALL_PROBE_COUNT][20] = {};
static int g_iWickedCallProbeSlot = 0;

// the probes timed on other threads, in microseconds, added in at the next WickedCall_ProbeFrame
static std::atomic<int64_t> g_iWickedCallProbeAnyMicro[WICKEDCALL_PROBE_COUNT];
static std::atomic<int32_t> g_iWickedCallProbeAnyCalls[WICKEDCALL_PROBE_COUNT];
static std::atomic<int64_t> g_iWickedCallProbeAnyLongestMicro[WICKEDCALL_PROBE_COUNT];

// Wicked tells this how long each buffer and texture creation, map, buffer update, present and shader, pipeline state or
// sampler creation took, on any thread ("gpu create", "gpu map", "present", "gpu shader")
static void WickedCall_ProbeDeviceCall(double dMilliseconds, const WickedDeviceCallInfo& info);
// and the profiler its GPU queries a frame ("profiler queries": the count as the probe's value) and its lock waits
static void WickedCall_ProbeProfilerQueries(uint32_t queries);
static void WickedCall_ProbeProfilerLockWait(double dMilliseconds);
static void WickedCall_ProbeProfilerLockHold(double dMilliseconds);
// and the main thread's steps, its CPU ranges whether or not profiling is on ("frame phase")
static void WickedCall_ProbeFramePhase(const char* pName, const char* pParents, double dMilliseconds);
// and each job that queued or ran 20 ms or more, on whichever thread ran it ("job stall")
static void WickedCall_ProbeJobStall(const WickedJobStallInfo& info);
// and a mesh kept from a remove while an object still used it (g_bWickedKeepMeshesInUse), with who asked
static void WickedCall_MeshInUseRemove(wiECS::Entity mesh, wiECS::Entity object);
static struct WickedCallProbeHook
{
	WickedCallProbeHook()
	{
		g_pfnWickedDeviceCall = WickedCall_ProbeDeviceCall;
		g_pfnWickedProfilerQueries = WickedCall_ProbeProfilerQueries;
		g_pfnWickedProfilerLockWait = WickedCall_ProbeProfilerLockWait;
		g_pfnWickedProfilerLockHold = WickedCall_ProbeProfilerLockHold;
		g_pfnWickedFramePhase = WickedCall_ProbeFramePhase;
		g_pfnWickedJobStall = WickedCall_ProbeJobStall;
		g_pfnWickedMeshInUseRemove = WickedCall_MeshInUseRemove;
	}
} g_WickedCallProbeHook;

// the slowest device call of each probe from 10 ms up, with its callers, kept for 20 frames (WickedCall_ProbeDetail, which
// reports it at 50 ms or the threshold asked for)
#define WICKEDCALL_PROBE_DETAIL_FLOOR 10.0
struct WickedCallProbeSlowCall
{
	double dMilliseconds = 0;
	int iFrame = -1000;
	DWORD dwThread = 0;
	char pWhat[96] = "";
	void* pStack[12] = {};
	USHORT iFrames = 0;
	bool bFormatted = false;
	char pDetail[768] = "";
};
static std::mutex g_WickedCallProbeSlowLock;
static WickedCallProbeSlowCall g_WickedCallProbeSlow[WICKEDCALL_PROBE_COUNT];
static std::atomic<int> g_iWickedCallProbeFrameNumber{ 0 };
static DWORD g_dwWickedCallProbeMainThread = 0;
DWORD g_dwWickedCallProbeExtraThread = 0;

// DbgHelp for the exe's pdb, set up on first use; its calls aren't thread safe, so they are made holding this lock
static std::mutex g_WickedCallSymbolLock;
static bool WickedCall_SymbolsReady(void)
{
	static int iReady = -1;
	if (iReady < 0)
	{
		SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
		iReady = SymInitialize(GetCurrentProcess(), NULL, TRUE) != FALSE ? 1 : 0;
	}
	return iReady == 1;
}

// the first eight meshes kept a session go to Guru-Crash.log (beside the exe) with the remove's call stack: removed
// entities' ids are handed out again, so the caller is one removing an id it no longer owned (or a master object deleted
// under its instances), and the object using the mesh says whose mesh it was
static void WickedCall_MeshInUseRemove(wiECS::Entity mesh, wiECS::Entity object)
{
	static std::atomic<int> iKept{ 0 };
	const int iThis = ++iKept;
	if (iThis > 9) return;
	void* pStack[24] = {};
	const USHORT iFrames = CaptureStackBackTrace(1, 24, pStack, NULL);
	std::string text;
	char pLine[1024];
	extern std::string GetTimestamp();
	if (iThis == 9)
	{
		sprintf_s(pLine, "\r\n==== MESH IN USE KEPT FROM A REMOVE (%s) ====\r\nMore than eight this session; the rest aren't logged.\r\n", GetTimestamp().c_str());
		text = pLine;
	}
	else
	{
		wiScene::Scene& scene = wiScene::GetScene();
		const wiScene::NameComponent* pMeshName = scene.names.GetComponent(mesh);
		const wiScene::NameComponent* pObjectName = scene.names.GetComponent(object);
		sprintf_s(pLine, "\r\n==== MESH IN USE KEPT FROM A REMOVE (%d of at most 8) ====\r\nTime:            %s\r\nThread:          %s\r\n", iThis, GetTimestamp().c_str(), GetCurrentThreadId() == g_dwWickedCallProbeMainThread ? "main" : "other");
		text += pLine;

		// the game objects that hold the mesh in their records, and the one whose frame is the object using it
		extern sObject** g_ObjectList;
		extern int* g_ObjectListRef;
		extern int g_iObjectListRefCount;
		int iMeshHolders = 0;
		std::string holders;
		sObject* pUser = m_ObjectManager.FindObjectFromWickedObjectEntityID(object);
		for (int iShortList = 0; iShortList < g_iObjectListRefCount; iShortList++)
		{
			sObject* pObject = g_ObjectList[g_ObjectListRef[iShortList]];
			if (!pObject || !pObject->ppMeshList) continue;
			for (int iM = 0; iM < pObject->iMeshCount; iM++)
			{
				sMesh* pMesh = pObject->ppMeshList[iM];
				if (!pMesh || (pMesh->wickedmeshindex != mesh && pMesh->master_wickedmeshindex != mesh)) continue;
				if (iMeshHolders++ < 6)
				{
					sprintf_s(pLine, "%s%d (mesh %d%s)", holders.empty() ? "" : ", ", (int)pObject->dwObjectNumber, iM, pMesh->wickedmeshindex == mesh ? "" : ", as its instance master");
					holders += pLine;
				}
				break;
			}
		}
		sprintf_s(pLine, "Mesh:            entity %u \"%s\", in the records of object %s\r\n", mesh, pMeshName ? pMeshName->name.c_str() : "", iMeshHolders > 0 ? holders.c_str() : "none");
		text += pLine;
		int iUserObject = pUser ? (int)pUser->dwObjectNumber : 0;
		sprintf_s(pLine, "Used by:         entity %u \"%s\", object %d", object, pObjectName ? pObjectName->name.c_str() : "", iUserObject);
		text += pLine;
		for (int e = 1; iUserObject > 0 && e <= g.entityelementlist; e++)
		{
			if (t.entityelement[e].obj == iUserObject) { sprintf_s(pLine, ", entity element %d's object", e); text += pLine; }
			if (t.entityelement[e].attachmentobj == iUserObject) { sprintf_s(pLine, ", entity element %d's attachment", e); text += pLine; }
		}
		text += "\r\nRemoved by:      (exe offsets for the pdb in brackets)\r\n";

		std::lock_guard<std::mutex> lockSymbols(g_WickedCallSymbolLock);
		const bool bSymbols = WickedCall_SymbolsReady();
		const DWORD64 dwExeBase = (DWORD64)GetModuleHandle(NULL);
		char pSymbolBuffer[sizeof(SYMBOL_INFO) + 256] = {};
		SYMBOL_INFO* pSymbol = (SYMBOL_INFO*)pSymbolBuffer;
		pSymbol->SizeOfStruct = sizeof(SYMBOL_INFO);
		pSymbol->MaxNameLen = 255;
		for (USHORT f = 0; f < iFrames; f++)
		{
			const DWORD64 dwAddress = (DWORD64)pStack[f];
			DWORD64 dwDisplacement = 0;
			const char* pName = (bSymbols && SymFromAddr(GetCurrentProcess(), dwAddress, &dwDisplacement, pSymbol)) ? pSymbol->Name : "?";
			IMAGEHLP_LINE64 line = {};
			line.SizeOfStruct = sizeof(IMAGEHLP_LINE64);
			DWORD dwLineDisplacement = 0;
			char pWhere[300] = "";
			if (bSymbols && SymGetLineFromAddr64(GetCurrentProcess(), dwAddress, &dwLineDisplacement, &line))
			{
				const char* pFile = strrchr(line.FileName, '\\');
				sprintf_s(pWhere, " %s:%u", pFile ? pFile + 1 : line.FileName, line.LineNumber);
			}
			sprintf_s(pLine, "  #%d  %s+0x%llx%s  [0x%llx]\r\n", (int)f, pName, dwDisplacement, pWhere, dwAddress - dwExeBase);
			text += pLine;
		}
	}

	char pLogPath[MAX_PATH];
	GetModuleFileNameA(NULL, pLogPath, MAX_PATH);
	char* pSlash = strrchr(pLogPath, '\\');
	if (pSlash) strcpy_s(pSlash + 1, MAX_PATH - (pSlash + 1 - pLogPath), "Guru-Crash.log");
	FILE* pFile = NULL;
	if (fopen_s(&pFile, pLogPath, "ab") == 0 && pFile)
	{
		fputs(text.c_str(), pFile);
		fclose(pFile);
	}
}

// milliseconds on the performance counter
double WickedCall_ProbeNow(void)
{
	static LARGE_INTEGER freq = {};
	if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	return (double)now.QuadPart * 1000.0 / (double)freq.QuadPart;
}

void WickedCall_ProbeAdd(int iProbe, double dMilliseconds)
{
	if (iProbe < 0 || iProbe >= WICKEDCALL_PROBE_COUNT) return;
	g_dWickedCallProbeFrame[iProbe] += dMilliseconds;
	g_iWickedCallProbeFrameCalls[iProbe]++;
	if (dMilliseconds > g_dWickedCallProbeFrameLongest[iProbe]) g_dWickedCallProbeFrameLongest[iProbe] = dMilliseconds;
}

void WickedCall_ProbeAddAnyThread(int iProbe, double dMilliseconds)
{
	if (iProbe < 0 || iProbe >= WICKEDCALL_PROBE_COUNT) return;
	int64_t iMicro = (int64_t)(dMilliseconds * 1000.0);
	g_iWickedCallProbeAnyMicro[iProbe] += iMicro;
	g_iWickedCallProbeAnyCalls[iProbe]++;
	int64_t iLongest = g_iWickedCallProbeAnyLongestMicro[iProbe].load();
	while (iMicro > iLongest && !g_iWickedCallProbeAnyLongestMicro[iProbe].compare_exchange_weak(iLongest, iMicro)) {}
}

// a slow call (over 50 ms): what, how long, the thread and who asked for it (twelve frames above the hook that called this)
static void WickedCall_ProbeRecordSlow(int iProbe, double dMilliseconds, const char* pWhat)
{
	WickedCallProbeSlowCall call;
	call.dMilliseconds = dMilliseconds;
	call.iFrame = g_iWickedCallProbeFrameNumber.load();
	call.dwThread = GetCurrentThreadId();
	strcpy_s(call.pWhat, pWhat);
	call.iFrames = CaptureStackBackTrace(2, 12, call.pStack, NULL);
	std::lock_guard<std::mutex> lock(g_WickedCallProbeSlowLock);
	WickedCallProbeSlowCall& slowest = g_WickedCallProbeSlow[iProbe];
	if (call.iFrame - slowest.iFrame > 20 || dMilliseconds > slowest.dMilliseconds) slowest = call;
}

// the frame costs since the last WickedCall_GetFrameCosts: each step's own time by name, and the submits' split (the
// presents of a frame added up until its "Submit" step, which holds them, ends)
struct WickedCallFrameCostStep
{
	std::string name;
	double dMilliseconds = 0;
};
static std::unordered_map<uint64_t, WickedCallFrameCostStep> g_WickedCallFrameCostSteps;
static WickedCallFrameCosts g_WickedCallFrameCosts;
static double g_dWickedCallFrameCostsSince = 0;
static std::atomic<int64_t> g_iWickedCallPresentMicro{ 0 };

static void WickedCall_FrameCostStep(const char* pName, double dMilliseconds)
{
	if (g_dWickedCallFrameCostsSince == 0) g_dWickedCallFrameCostsSince = WickedCall_ProbeNow();
	uint64_t key = 14695981039346656037ULL;
	for (const char* p = pName; *p; p++) key = (key ^ (uint8_t)*p) * 1099511628211ULL;
	WickedCallFrameCostStep& step = g_WickedCallFrameCostSteps[key];
	if (step.name.empty()) step.name = pName;
	step.dMilliseconds += dMilliseconds;
	WickedCallFrameCosts& costs = g_WickedCallFrameCosts;
	if (strcmp(pName, "outside ranges") == 0)
	{
		// a frame's start: a present since the last submit was outside the frame (a loading screen's)
		costs.iFrames++;
		g_iWickedCallPresentMicro.store(0);
	}
	else if (strcmp(pName, "Submit") == 0)
	{
		double dPresent = (double)g_iWickedCallPresentMicro.exchange(0) / 1000.0;
		if (dPresent > dMilliseconds) dPresent = dMilliseconds;
		const double dExecute = dMilliseconds - dPresent;
		costs.iSubmits++;
		costs.dSubmit += dMilliseconds;
		costs.dPresent += dPresent;
		costs.dExecute += dExecute;
		if (dMilliseconds > costs.dSubmitMax) costs.dSubmitMax = dMilliseconds;
		if (dPresent > costs.dPresentMax) costs.dPresentMax = dPresent;
		if (dExecute > costs.dExecuteMax) costs.dExecuteMax = dExecute;
	}
}

bool WickedCall_GetFrameCosts(WickedCallFrameCosts* pCosts)
{
	WickedCallFrameCosts& costs = g_WickedCallFrameCosts;
	if (!pCosts || costs.iFrames == 0) return false;
	const double dNow = WickedCall_ProbeNow();
	*pCosts = costs;
	pCosts->dWindowMs = dNow - g_dWickedCallFrameCostsSince;
	extern bool g_bNoVSync;
	pCosts->bVSync = master.swapChain.desc.vsync && !g_bNoVSync;
	pCosts->steps.clear();
	for (auto& it : g_WickedCallFrameCostSteps)
	{
		if (it.second.dMilliseconds <= 0) continue;
		pCosts->steps.push_back(std::make_pair(it.second.name, it.second.dMilliseconds));
		it.second.dMilliseconds = 0;
	}
	costs = WickedCallFrameCosts();
	g_dWickedCallFrameCostsSince = dNow;
	return true;
}

// the game's own GPU timing, off until switched on: a timestamp at each command list's start and end and round the
// named spans in them (the hooks in wiGraphicsDevice_DX11.cpp), in one of eight frame slots, each with a disjoint query
// for the GPU's clock. A slot is read eight frames later if the GPU has finished it (GetData without a flush, never
// waited for), else that frame is left out. No locks: a span takes its place in the slot with an atomic count, and is
// begun and ended by whichever thread records its list; the slots are read on the main thread at the submit
#define WICKEDCALL_GPU_SLOTS 8
#define WICKEDCALL_GPU_SPANS 96
struct WickedCallGpuSpan
{
	char pName[48] = "";
	bool bList = false;
	bool bEnded = false;
};
struct WickedCallGpuSlot
{
	ID3D11Query* pDisjoint = nullptr;
	ID3D11Query* pStamps[WICKEDCALL_GPU_SPANS * 2] = {};
	WickedCallGpuSpan spans[WICKEDCALL_GPU_SPANS];
	std::atomic<uint32_t> count{ 0 };
	bool bPending = false;
};
static WickedCallGpuSlot g_WickedCallGpuSlots[WICKEDCALL_GPU_SLOTS];
static uint32_t g_iWickedCallGpuSlot = 0;
static bool g_bWickedCallGpuWanted = false, g_bWickedCallGpuOn = false;
static int g_iWickedCallGpuMade = 0; // 1 the queries made, -1 they couldn't be
static int g_iWickedCallGpuList[wiGraphics::COMMANDLIST_COUNT];
struct WickedCallGpuSum
{
	std::string name;
	bool bList = false;
	double dMilliseconds = 0;
};
static std::unordered_map<uint64_t, WickedCallGpuSum> g_WickedCallGpuSums;
static WickedCallGpuCosts g_WickedCallGpuCosts;

static int WickedCall_GpuRangeBegin(uint8_t cmd, const char* pName)
{
	if (!g_bWickedCallGpuOn) return -1;
	WickedCallGpuSlot& slot = g_WickedCallGpuSlots[g_iWickedCallGpuSlot];
	const uint32_t span = slot.count.fetch_add(1);
	if (span >= WICKEDCALL_GPU_SPANS) return -1;
	strncpy_s(slot.spans[span].pName, pName ? pName : "", _TRUNCATE);
	slot.spans[span].bList = false;
	slot.spans[span].bEnded = false;
	ID3D11DeviceContext* pContext = (ID3D11DeviceContext*)wiRenderer::GetDevice()->GetDeviceContext(cmd);
	if (!pContext) return -1;
	pContext->End(slot.pStamps[span * 2]);
	return (int)span;
}

static void WickedCall_GpuRangeEnd(uint8_t cmd, int iRange)
{
	if (!g_bWickedCallGpuOn || iRange < 0 || iRange >= WICKEDCALL_GPU_SPANS) return;
	WickedCallGpuSlot& slot = g_WickedCallGpuSlots[g_iWickedCallGpuSlot];
	ID3D11DeviceContext* pContext = (ID3D11DeviceContext*)wiRenderer::GetDevice()->GetDeviceContext(cmd);
	if (!pContext) return;
	pContext->End(slot.pStamps[iRange * 2 + 1]);
	slot.spans[iRange].bEnded = true;
}

static void WickedCall_GpuListBegin(uint8_t cmd, const char* pTag)
{
	if (cmd >= wiGraphics::COMMANDLIST_COUNT) return;
	const int iSpan = WickedCall_GpuRangeBegin(cmd, (pTag && pTag[0]) ? pTag : "(unnamed list)");
	g_iWickedCallGpuList[cmd] = iSpan;
	if (iSpan >= 0) g_WickedCallGpuSlots[g_iWickedCallGpuSlot].spans[iSpan].bList = true;
}

static void WickedCall_GpuListFinish(uint8_t cmd)
{
	if (cmd >= wiGraphics::COMMANDLIST_COUNT) return;
	WickedCall_GpuRangeEnd(cmd, g_iWickedCallGpuList[cmd]);
	g_iWickedCallGpuList[cmd] = -1;
}

// a finished slot's times added to the sums, or the frame counted as missed
static void WickedCall_GpuRead(ID3D11DeviceContext* pImmediate, WickedCallGpuSlot& slot)
{
	WickedCallGpuCosts& costs = g_WickedCallGpuCosts;
	D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint = {};
	if (pImmediate->GetData(slot.pDisjoint, &disjoint, sizeof(disjoint), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK || disjoint.Disjoint || disjoint.Frequency == 0)
	{
		costs.iMissed++;
		return;
	}
	const uint32_t count = std::min(slot.count.load(), (uint32_t)WICKEDCALL_GPU_SPANS);
	double milliseconds[WICKEDCALL_GPU_SPANS];
	UINT64 first = UINT64_MAX, last = 0;
	for (uint32_t i = 0; i < count; i++)
	{
		milliseconds[i] = -1;
		if (!slot.spans[i].bEnded) continue;
		UINT64 begin = 0, end = 0;
		if (pImmediate->GetData(slot.pStamps[i * 2], &begin, sizeof(begin), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK
			|| pImmediate->GetData(slot.pStamps[i * 2 + 1], &end, sizeof(end), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK || end < begin)
		{
			costs.iMissed++;
			return;
		}
		milliseconds[i] = (double)(end - begin) * 1000.0 / (double)disjoint.Frequency;
		if (slot.spans[i].bList)
		{
			if (begin < first) first = begin;
			if (end > last) last = end;
		}
	}
	const double dFrame = last > first ? (double)(last - first) * 1000.0 / (double)disjoint.Frequency : -1.0;
	if (dFrame < 0 || dFrame > 1000.0)
	{
		costs.iMissed++;
		return;
	}
	costs.iFrames++;
	costs.dGpu += dFrame;
	if (dFrame > costs.dGpuMax) costs.dGpuMax = dFrame;
	for (uint32_t i = 0; i < count; i++)
	{
		if (milliseconds[i] < 0) continue;
		uint64_t key = slot.spans[i].bList ? 1099511628211ULL : 14695981039346656037ULL;
		for (const char* p = slot.spans[i].pName; *p; p++) key = (key ^ (uint8_t)*p) * 1099511628211ULL;
		WickedCallGpuSum& sum = g_WickedCallGpuSums[key];
		if (sum.name.empty())
		{
			sum.name = slot.spans[i].pName;
			sum.bList = slot.spans[i].bList;
		}
		sum.dMilliseconds += milliseconds[i];
	}
}

static bool WickedCall_GpuMake(void)
{
	ID3D11Device* pDevice = (ID3D11Device*)wiRenderer::GetDevice()->GetDeviceForIMGUI();
	if (!pDevice) return false;
	D3D11_QUERY_DESC stamp = { D3D11_QUERY_TIMESTAMP, 0 };
	D3D11_QUERY_DESC disjoint = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
	for (int s = 0; s < WICKEDCALL_GPU_SLOTS; s++)
	{
		WickedCallGpuSlot& slot = g_WickedCallGpuSlots[s];
		if (FAILED(pDevice->CreateQuery(&disjoint, &slot.pDisjoint))) return false;
		for (int i = 0; i < WICKEDCALL_GPU_SPANS * 2; i++)
			if (FAILED(pDevice->CreateQuery(&stamp, &slot.pStamps[i]))) return false;
	}
	return true;
}

// the submit's start (bEnd false) begins the frame's disjoint query; its end ends it, reads the slot written eight frames
// ago and takes up the switch for the next frame
static void WickedCall_GpuSubmit(bool bEnd)
{
	ID3D11DeviceContext* pImmediate = (ID3D11DeviceContext*)wiRenderer::GetDevice()->GetImmediateForIMGUI();
	if (!pImmediate) return;
	if (!bEnd)
	{
		if (g_bWickedCallGpuOn) pImmediate->Begin(g_WickedCallGpuSlots[g_iWickedCallGpuSlot].pDisjoint);
		return;
	}
	if (g_bWickedCallGpuOn)
	{
		WickedCallGpuSlot& slot = g_WickedCallGpuSlots[g_iWickedCallGpuSlot];
		pImmediate->End(slot.pDisjoint);
		slot.bPending = true;
	}
	const uint32_t next = (g_iWickedCallGpuSlot + 1) % WICKEDCALL_GPU_SLOTS;
	WickedCallGpuSlot& old = g_WickedCallGpuSlots[next];
	if (old.bPending)
	{
		WickedCall_GpuRead(pImmediate, old);
		old.bPending = false;
	}
	if (g_bWickedCallGpuWanted && g_iWickedCallGpuMade == 0) g_iWickedCallGpuMade = WickedCall_GpuMake() ? 1 : -1;
	g_bWickedCallGpuOn = g_bWickedCallGpuWanted && g_iWickedCallGpuMade == 1;
	g_iWickedCallGpuSlot = next;
	old.count = 0;
}

void WickedCall_SetGpuTiming(bool bOn)
{
	g_bWickedCallGpuWanted = bOn;
}

bool WickedCall_GetGpuTiming(void)
{
	return g_bWickedCallGpuOn;
}

bool WickedCall_GetGpuFrameCosts(WickedCallGpuCosts* pCosts)
{
	WickedCallGpuCosts& costs = g_WickedCallGpuCosts;
	if (!pCosts || costs.iFrames == 0) return false;
	*pCosts = costs;
	pCosts->lists.clear();
	pCosts->parts.clear();
	for (auto& it : g_WickedCallGpuSums)
	{
		if (it.second.dMilliseconds <= 0) continue;
		(it.second.bList ? pCosts->lists : pCosts->parts).push_back(std::make_pair(it.second.name, it.second.dMilliseconds));
		it.second.dMilliseconds = 0;
	}
	costs = WickedCallGpuCosts();
	return true;
}

static struct WickedCallGpuHook
{
	WickedCallGpuHook()
	{
		for (int& iList : g_iWickedCallGpuList) iList = -1;
		g_pfnWickedListBegin = WickedCall_GpuListBegin;
		g_pfnWickedListFinish = WickedCall_GpuListFinish;
		g_pfnWickedSubmit = WickedCall_GpuSubmit;
		g_pfnWickedGpuRangeBegin = WickedCall_GpuRangeBegin;
		g_pfnWickedGpuRangeEnd = WickedCall_GpuRangeEnd;
	}
} g_WickedCallGpuHook;

static void WickedCall_ProbeDeviceCall(double dMilliseconds, const WickedDeviceCallInfo& info)
{
	if (info.call == 2) g_iWickedCallPresentMicro += (int64_t)(dMilliseconds * 1000.0);
	int iProbe = WICKEDCALL_PROBE_PRESENT;
	if (info.call == 0) iProbe = WICKEDCALL_PROBE_GPU_CREATE;
	else if (info.call == 1) iProbe = WICKEDCALL_PROBE_GPU_MAP;
	else if (info.call == 3) iProbe = WICKEDCALL_PROBE_GPU_SHADER;
	WickedCall_ProbeAddAnyThread(iProbe, dMilliseconds);
	if (dMilliseconds < WICKEDCALL_PROBE_DETAIL_FLOOR) return;
	char pWhat[96];
	if (info.call == 0 && info.width > 0)
		sprintf_s(pWhat, "%s %ux%u format %u", info.op, info.width, info.height, info.format);
	else if (info.bytes > 0)
		sprintf_s(pWhat, "%s %llu B", info.op, (unsigned long long)info.bytes);
	else
		sprintf_s(pWhat, "%s", info.op);
	WickedCall_ProbeRecordSlow(iProbe, dMilliseconds, pWhat);
}

static void WickedCall_ProbeProfilerQueries(uint32_t queries)
{
	WickedCall_ProbeAddAnyThread(WICKEDCALL_PROBE_PROFILER_QUERIES, (double)queries);
}

static void WickedCall_ProbeProfilerLockWait(double dMilliseconds)
{
	WickedCall_ProbeAddAnyThread(WICKEDCALL_PROBE_PROFILER_LOCK, dMilliseconds);
}

static void WickedCall_ProbeProfilerLockHold(double dMilliseconds)
{
	WickedCall_ProbeAddAnyThread(WICKEDCALL_PROBE_PROFILER_HOLD, dMilliseconds);
	if (dMilliseconds >= WICKEDCALL_PROBE_DETAIL_FLOOR) WickedCall_ProbeRecordSlow(WICKEDCALL_PROBE_PROFILER_HOLD, dMilliseconds, "profiler lock held");
}

// each step's own time, without the steps inside it, so a stall is named by the innermost step it was in; a step over 50 ms
// is kept with its parents as the detail (no callers: the step's name says where it is)
// each frame's three longest steps and its total, the slowest frame from 10 ms up kept for 20 frames with them ("frame
// phase" asked with a threshold); "outside ranges" comes once a frame, at the next frame's start, so it closes the frame
struct WickedCallFrameStep
{
	char pName[64] = "";
	char pParents[160] = "";
	double dMilliseconds = 0;
};
static WickedCallFrameStep g_WickedCallFrameTop[3];
static double g_dWickedCallFrameTotal = 0;
static WickedCallProbeSlowCall g_WickedCallProbeSlowFrame;

static void WickedCall_ProbeFrameStep(const char* pName, const char* pParents, double dMilliseconds)
{
	g_dWickedCallFrameTotal += dMilliseconds;
	for (int i = 0; i < 3; i++)
	{
		if (dMilliseconds <= g_WickedCallFrameTop[i].dMilliseconds) continue;
		for (int j = 2; j > i; j--) g_WickedCallFrameTop[j] = g_WickedCallFrameTop[j - 1];
		strcpy_s(g_WickedCallFrameTop[i].pName, pName);
		strcpy_s(g_WickedCallFrameTop[i].pParents, pParents ? pParents : "");
		g_WickedCallFrameTop[i].dMilliseconds = dMilliseconds;
		break;
	}
	if (strcmp(pName, "outside ranges") != 0) return;

	if (g_dWickedCallFrameTotal >= WICKEDCALL_PROBE_DETAIL_FLOOR)
	{
		WickedCallProbeSlowCall frame;
		frame.dMilliseconds = g_dWickedCallFrameTotal;
		frame.iFrame = g_iWickedCallProbeFrameNumber.load();
		frame.dwThread = GetCurrentThreadId();
		int iLen = sprintf_s(frame.pDetail, "frame %.0f ms:", g_dWickedCallFrameTotal);
		for (int i = 0; i < 3 && iLen > 0; i++)
		{
			const WickedCallFrameStep& step = g_WickedCallFrameTop[i];
			if (step.dMilliseconds <= 0) break;
			if (step.pParents[0])
				iLen += sprintf_s(frame.pDetail + iLen, sizeof(frame.pDetail) - iLen, "%s %s %.0f ms, in %s", i ? ";" : "", step.pName, step.dMilliseconds, step.pParents);
			else
				iLen += sprintf_s(frame.pDetail + iLen, sizeof(frame.pDetail) - iLen, "%s %s %.0f ms", i ? ";" : "", step.pName, step.dMilliseconds);
		}
		// and its three dearest entity turns in the Lua loop (M-LUA.cpp)
		void lua_lastframeentitycosts(char* pText, int iSize);
		char pLua[256];
		lua_lastframeentitycosts(pLua, sizeof(pLua));
		if (pLua[0] && iLen > 0)
		{
			int iWrote = _snprintf_s(frame.pDetail + iLen, sizeof(frame.pDetail) - iLen, _TRUNCATE, " [%s]", pLua);
			iLen = iWrote < 0 ? -1 : iLen + iWrote;
		}
		// a frame that began inside ranges names them: a range never ended stops the outside time being measured
		if (pParents && pParents[0] && iLen > 0) _snprintf_s(frame.pDetail + iLen, sizeof(frame.pDetail) - iLen, _TRUNCATE, " [began inside %s]", pParents);
		frame.bFormatted = true;
		std::lock_guard<std::mutex> lock(g_WickedCallProbeSlowLock);
		if (frame.iFrame - g_WickedCallProbeSlowFrame.iFrame > 20 || frame.dMilliseconds > g_WickedCallProbeSlowFrame.dMilliseconds) g_WickedCallProbeSlowFrame = frame;
	}
	for (int i = 0; i < 3; i++) g_WickedCallFrameTop[i] = WickedCallFrameStep();
	g_dWickedCallFrameTotal = 0;
}

static void WickedCall_ProbeFramePhase(const char* pName, const char* pParents, double dMilliseconds)
{
	WickedCall_FrameCostStep(pName, dMilliseconds);
	WickedCall_ProbeAdd(WICKEDCALL_PROBE_FRAME_PHASE, dMilliseconds);
	WickedCall_ProbeFrameStep(pName, pParents, dMilliseconds);
	if (dMilliseconds >= 1000.0)
	{
		// a step of a second or more goes in the log at once (level loads and test game starts render frames too)
		char pLog[320];
		sprintf_s(pLog, "Frame step of %.0f ms: %s%s%s", dMilliseconds, pName, (pParents && pParents[0]) ? ", in " : "", pParents ? pParents : "");
		void timestampactivity(int i, char* desc_s);
		timestampactivity(0, pLog);
	}
	if (dMilliseconds < 50.0) return;
	WickedCallProbeSlowCall call;
	call.dMilliseconds = dMilliseconds;
	call.iFrame = g_iWickedCallProbeFrameNumber.load();
	call.dwThread = GetCurrentThreadId();
	if (pParents && pParents[0])
		sprintf_s(call.pDetail, "%s %.0f ms, in %s", pName, dMilliseconds, pParents);
	else
		sprintf_s(call.pDetail, "%s %.0f ms", pName, dMilliseconds);
	call.bFormatted = true;
	std::lock_guard<std::mutex> lock(g_WickedCallProbeSlowLock);
	WickedCallProbeSlowCall& slowest = g_WickedCallProbeSlow[WICKEDCALL_PROBE_FRAME_PHASE];
	if (call.iFrame - slowest.iFrame > 20 || dMilliseconds > slowest.dMilliseconds) slowest = call;
}

// a job's name from its function's type name: MSVC names a lambda by the function it was written in ("class `public:
// void __cdecl wiScene::Scene::RunHierarchyUpdateSystem(class wiJobSystem::context & __ptr64)'::`2'::<lambda_1>" is
// "wiScene::Scene::RunHierarchyUpdateSystem lambda_1"); any other name as it is
static void WickedCall_JobName(const char* pType, char* pOut, size_t size)
{
	const char* pStart = strchr(pType, '`');
	const char* pEnd = pStart ? strchr(pStart, '(') : nullptr;
	if (!pStart || !pEnd)
	{
		strncpy_s(pOut, size, pType, _TRUNCATE);
		return;
	}
	const char* pFunction = pEnd;
	while (pFunction > pStart + 1 && pFunction[-1] != ' ') pFunction--;
	const char* pLambda = strstr(pEnd, "<lambda_");
	const char* pLambdaEnd = pLambda ? strchr(pLambda, '>') : nullptr;
	if (pLambda && pLambdaEnd)
		sprintf_s(pOut, size, "%.*s %.*s", (int)(pEnd - pFunction), pFunction, (int)(pLambdaEnd - pLambda - 1), pLambda + 1);
	else
		sprintf_s(pOut, size, "%.*s", (int)(pEnd - pFunction), pFunction);
}

// the job stalls to log, written by the main thread at its next WickedCall_ProbeFrame (any thread may add one)
static std::mutex g_WickedCallJobStallLock;
static std::vector<std::string> g_WickedCallJobStallLog;

static void WickedCall_ProbeJobStall(const WickedJobStallInfo& info)
{
	WickedCall_ProbeAddAnyThread(WICKEDCALL_PROBE_JOB_STALL, info.runMilliseconds);
	char pName[160];
	WickedCall_JobName(info.name ? info.name : "", pName, sizeof(pName));
	const DWORD dwThread = GetCurrentThreadId();
	const char* pThread = dwThread == g_dwWickedCallProbeMainThread ? "main" : (dwThread == g_dwWickedCallProbeExtraThread ? "extra" : "worker");
	const char* pWait = info.waitingFor == nullptr ? "" : (info.waitingFor == info.context ? ", in a wait on its own context" : ", in a wait on another context");
	WickedCallProbeSlowCall call;
	call.dMilliseconds = info.runMilliseconds > info.queuedMilliseconds ? info.runMilliseconds : info.queuedMilliseconds;
	call.iFrame = g_iWickedCallProbeFrameNumber.load();
	call.dwThread = dwThread;
	sprintf_s(call.pDetail, "%s ran %.0f ms (queued %.0f ms), %s thread%s, %u job%s, core %u to %u", pName, info.runMilliseconds,
		info.queuedMilliseconds, pThread, pWait, info.jobs, info.jobs == 1 ? "" : "s", info.coreStart, info.coreEnd);
	call.bFormatted = true;
	std::lock_guard<std::mutex> lock(g_WickedCallJobStallLock);
	if (g_WickedCallJobStallLog.size() < 64) g_WickedCallJobStallLog.push_back(std::string("Job stall: ") + call.pDetail);
	std::lock_guard<std::mutex> lockSlow(g_WickedCallProbeSlowLock);
	WickedCallProbeSlowCall& slowest = g_WickedCallProbeSlow[WICKEDCALL_PROBE_JOB_STALL];
	if (call.iFrame - slowest.iFrame > 20 || call.dMilliseconds > slowest.dMilliseconds) slowest = call;
}

const char* WickedCall_ProbeDetail(const char* pName, float fMinMs)
{
	int iProbe = -1;
	for (int i = 0; i < WICKEDCALL_PROBE_COUNT; i++) if (_stricmp(pName, g_pWickedCallProbeNames[i]) == 0) iProbe = i;
	if (iProbe != WICKEDCALL_PROBE_GPU_CREATE && iProbe != WICKEDCALL_PROBE_GPU_MAP && iProbe != WICKEDCALL_PROBE_PRESENT && iProbe != WICKEDCALL_PROBE_PROFILER_HOLD
		&& iProbe != WICKEDCALL_PROBE_GPU_SHADER && iProbe != WICKEDCALL_PROBE_FRAME_PHASE && iProbe != WICKEDCALL_PROBE_JOB_STALL) return "";
	double dMinMs = (fMinMs < 0) ? 50.0 : ((fMinMs < WICKEDCALL_PROBE_DETAIL_FLOOR) ? WICKEDCALL_PROBE_DETAIL_FLOOR : fMinMs);
	std::lock_guard<std::mutex> lock(g_WickedCallProbeSlowLock);
	WickedCallProbeSlowCall& slowest = (iProbe == WICKEDCALL_PROBE_FRAME_PHASE && fMinMs >= 0) ? g_WickedCallProbeSlowFrame : g_WickedCallProbeSlow[iProbe];
	if (g_iWickedCallProbeFrameNumber.load() - slowest.iFrame > 20) return "";
	if (slowest.dMilliseconds < dMinMs) return "";
	if (!slowest.bFormatted)
	{
		// the callers' names from the exe's pdb
		std::lock_guard<std::mutex> lockSymbols(g_WickedCallSymbolLock);
		const bool bSymbols = WickedCall_SymbolsReady();
		const char* pThread = slowest.dwThread == g_dwWickedCallProbeMainThread ? "main" : (slowest.dwThread == g_dwWickedCallProbeExtraThread ? "extra" : "worker");
		int iLen = sprintf_s(slowest.pDetail, "%s %.0f ms, %s thread", slowest.pWhat, slowest.dMilliseconds, pThread);
		char pSymbolBuffer[sizeof(SYMBOL_INFO) + 256] = {};
		SYMBOL_INFO* pSymbol = (SYMBOL_INFO*)pSymbolBuffer;
		pSymbol->SizeOfStruct = sizeof(SYMBOL_INFO);
		pSymbol->MaxNameLen = 255;
		int iNamed = 0;
		for (USHORT f = 0; f < slowest.iFrames && iNamed < 6 && iLen > 0 && iLen < (int)sizeof(slowest.pDetail) - 80; f++)
		{
			DWORD64 dwDisplacement = 0;
			if (!bSymbols || !SymFromAddr(GetCurrentProcess(), (DWORD64)slowest.pStack[f], &dwDisplacement, pSymbol)) continue;
			iLen += sprintf_s(slowest.pDetail + iLen, sizeof(slowest.pDetail) - iLen, "%s%s", iNamed == 0 ? ": " : " < ", pSymbol->Name);
			iNamed++;
		}
		slowest.bFormatted = true;
	}
	// a copy, as another thread may replace the record once the lock is let go
	static char pResult[sizeof(slowest.pDetail)];
	strcpy_s(pResult, slowest.pDetail);
	return pResult;
}

// once a frame: the frame's totals join the last 20 frames'
void WickedCall_ProbeFrame(void)
{
	g_dwWickedCallProbeMainThread = GetCurrentThreadId();
	g_iWickedCallProbeFrameNumber++;
	{
		// the job stalls since the last frame, to the log (at most 3000 lines a session)
		static int iJobStallLines = 0;
		std::vector<std::string> lines;
		{
			std::lock_guard<std::mutex> lock(g_WickedCallJobStallLock);
			lines.swap(g_WickedCallJobStallLog);
		}
		void timestampactivity(int i, char* desc_s);
		for (std::string& line : lines)
		{
			if (iJobStallLines++ >= 3000) break;
			timestampactivity(0, (char*)line.c_str());
		}
	}
	for (int i = 0; i < WICKEDCALL_PROBE_COUNT; i++)
	{
		double dAnyLongest = g_iWickedCallProbeAnyLongestMicro[i].exchange(0) / 1000.0;
		g_fWickedCallProbeMilliseconds[i][g_iWickedCallProbeSlot] = (float)(g_dWickedCallProbeFrame[i] + g_iWickedCallProbeAnyMicro[i].exchange(0) / 1000.0);
		g_fWickedCallProbeCalls[i][g_iWickedCallProbeSlot] = (float)(g_iWickedCallProbeFrameCalls[i] + g_iWickedCallProbeAnyCalls[i].exchange(0));
		g_fWickedCallProbeLongest[i][g_iWickedCallProbeSlot] = (float)(dAnyLongest > g_dWickedCallProbeFrameLongest[i] ? dAnyLongest : g_dWickedCallProbeFrameLongest[i]);
		g_dWickedCallProbeFrame[i] = 0;
		g_iWickedCallProbeFrameCalls[i] = 0;
		g_dWickedCallProbeFrameLongest[i] = 0;
	}
	g_iWickedCallProbeSlot = (g_iWickedCallProbeSlot + 1) % 20;
}

// a probe's milliseconds and calls a frame, averaged over the last 20 frames, and the longest single call among them;
// false for an unknown name
bool WickedCall_ProbeGet(const char* pName, float* pMilliseconds, float* pCalls, float* pLongest)
{
	for (int i = 0; i < WICKEDCALL_PROBE_COUNT; i++)
	{
		if (_stricmp(pName, g_pWickedCallProbeNames[i]) != 0) continue;
		float fMilliseconds = 0, fCalls = 0, fLongest = 0;
		for (int s = 0; s < 20; s++)
		{
			fMilliseconds += g_fWickedCallProbeMilliseconds[i][s];
			fCalls += g_fWickedCallProbeCalls[i][s];
			if (g_fWickedCallProbeLongest[i][s] > fLongest) fLongest = g_fWickedCallProbeLongest[i][s];
		}
		*pMilliseconds = fMilliseconds / 20.0f;
		*pCalls = fCalls / 20.0f;
		if (pLongest) *pLongest = fLongest;
		return true;
	}
	return false;
}

void WickedCall_UpdateTreeWind(float wind)
{
	wiScene::WeatherComponent* weather = wiScene::GetScene().weathers.GetComponent(g_weatherEntityID);
	if (weather)
	{
		weather->tree_wind = wind;
	}
}

// terrain heights under the water, so the ocean's waves fade out over shallow water and stay flat over low land
// (wiOcean::SetShoreHeightMap). Heights rather than depths, so SetWaterHeight needs no rebuild. Covers the
// editable area; beyond it the water counts as deep
#define WATERSHOREMAP_SIZE 1024
#define WATERSHOREMAP_SHOREDEPTH 200.0f // water this deep (world units) or deeper gets full waves
void WickedCall_UpdateWaterShoreMap(void)
{
	static Texture texShoreHeightMap;
	float fEditable = GGTerrain::GGTerrain_GetEditableSize();
	std::vector<float> heights(WATERSHOREMAP_SIZE * WATERSHOREMAP_SIZE);
	LARGE_INTEGER iStart, iEnd, iFreq;
	QueryPerformanceCounter(&iStart);
	if (fEditable <= 0 || !GGTerrain::GGTerrain_GetHeightMap(WATERSHOREMAP_SIZE, WATERSHOREMAP_SIZE, heights.data()))
	{
		wiOcean::SetShoreHeightMap(nullptr, 0, 0, 0, 0);
		return;
	}

	TextureDesc texDesc = {};
	texDesc.BindFlags = BIND_SHADER_RESOURCE;
	texDesc.SampleCount = 1;
	texDesc.MipLevels = 1;
	texDesc.ArraySize = 1;
	texDesc.Format = FORMAT_R32_FLOAT;
	texDesc.Usage = USAGE_IMMUTABLE;
	texDesc.Width = WATERSHOREMAP_SIZE;
	texDesc.Height = WATERSHOREMAP_SIZE;
	SubresourceData initData = {};
	initData.pSysMem = heights.data();
	initData.SysMemPitch = WATERSHOREMAP_SIZE * sizeof(float);
	wiRenderer::GetDevice()->CreateTexture(&texDesc, &initData, &texShoreHeightMap);

	// GGTerrain_GetHeightMap samples both edges of the area, so each sample is a texel centre half a step in
	float fStep = (2.0f * fEditable) / (WATERSHOREMAP_SIZE - 1);
	float fMin = -fEditable - fStep * 0.5f;
	wiOcean::SetShoreHeightMap(&texShoreHeightMap, fMin, fMin, fStep * WATERSHOREMAP_SIZE, WATERSHOREMAP_SHOREDEPTH);

	QueryPerformanceCounter(&iEnd);
	QueryPerformanceFrequency(&iFreq);
	char pLog[256];
	sprintf_s(pLog, "Water shore map: %d x %d over %.0f units in %.0f ms", WATERSHOREMAP_SIZE, WATERSHOREMAP_SIZE, 2.0f * fEditable, (iEnd.QuadPart - iStart.QuadPart) * 1000.0 / iFreq.QuadPart);
	extern void timestampactivity(int i, char* desc_s);
	timestampactivity(0, pLog);
}

// how brightly the sun shines through tree leaves seen against it (the editor's Subsurface Scattering slider)
void WickedCall_UpdateTreeSubsurface(float sss)
{
	wiScene::WeatherComponent* weather = wiScene::GetScene().weathers.GetComponent(g_weatherEntityID);
	if (weather)
	{
		weather->tree_sss = sss;
	}
}

// tree and foliage sway speed, set apart from the amount; 0 ties it to the amount as before
void WickedCall_UpdateTreeWindSpeed(float speed)
{
	wiScene::WeatherComponent* weather = wiScene::GetScene().weathers.GetComponent(g_weatherEntityID);
	if (weather)
	{
		weather->tree_wind_speed = speed;
	}
}

void WickedCall_UpdateWaterHeight(float height)
{
	wiScene::WeatherComponent* weather = wiScene::GetScene().weathers.GetComponent(g_weatherEntityID);
	if (weather)
	{
		weather->oceanParameters.waterHeight = height;
	}
}

void WickedCall_RemoveObjectTextures(sObject* pObject)
{
	for (int i = 0; i < pObject->iMeshCount; i++)
	{
		sMesh* pMesh = pObject->ppMeshList[i];
		if (pMesh)
		{
			// Remove mesh texures
			for (int slot = 0; slot < pMesh->dwTextureCount; slot++)
			{
				pMesh->pTextures[slot].pName[0] = 0;
			}

			// Remove Wicked material textures
			wiScene::MeshComponent* mesh = wiScene::GetScene().meshes.GetComponent(pMesh->wickedmeshindex);
			if (mesh)
			{
				// get material from mesh
				uint64_t materialEntity = mesh->subsets[0].materialID;
				wiScene::MaterialComponent* pObjectMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
				if (pObjectMaterial)
				{
					for (int slot = 0; slot < wiScene::MaterialComponent::TEXTURESLOT_COUNT; slot++)
					{
						pObjectMaterial->textures[slot].name = "";
						pObjectMaterial->textures[slot].resource = nullptr;
						pObjectMaterial->SetDirty();
					}
				}
			}
		}
	}
}

void WickedCall_SetExposure(float exposure)
{
	master.masterrenderer.setExposure(exposure);
}

// the committed memory at each step of the next scene file loads (particle effects), one log line a load: armed for the
// first loads of each test game, as a start that loads the game's particle pools at init committed ~9 MB a load that
// came back only over the first game frame (a diagnostic)
static int g_iLoadProbeLoads = 0;
static int g_iLoadProbeSteps = 0;
static int g_iLoadProbeKB[8];
static int g_iLoadProbeLastKB = 0;

void WickedCall_ArmLoadProbe(int iLoads)
{
	g_iLoadProbeLoads = iLoads;
	g_iLoadProbeLastKB = SMEMAvailable(1);
}

static void WickedCall_LoadProbeStep(void)
{
	if (g_iLoadProbeLoads > 0 && g_iLoadProbeSteps < 8) g_iLoadProbeKB[g_iLoadProbeSteps++] = SMEMAvailable(1);
}

#ifdef WICKEDPARTICLESYSTEM
uint32_t WickedCall_LoadWiSceneDirect(Scene& scene2,char* filename, bool attached, char* changename, char* changenameto)
{
#ifdef OPTICK_ENABLE
	OPTICK_EVENT();
#endif

	Entity root = 0;

	XMMATRIX& transformMatrix = XMMatrixIdentity();
	
	wiArchive archive(filename, true);
	if (archive.IsOpen())
	{
		if (archive.IsReadMode())
		{
			uint32_t reserved;
			archive >> reserved;
		}
		else
		{
			uint32_t reserved = 0;
			archive << reserved;
		}

		//PE: Keeping this alive to keep serialized resources alive until entity serialization ends:
		wiResourceManager::ResourceSerializer resource_seri;
		if (archive.GetVersion() >= 63)
		{
			wiResourceManager::Serialize(archive, resource_seri);
		}
		WickedCall_LoadProbeStep(); // the file read, its embedded resources kept

		EntitySerializer seri;

		scene2.names.Serialize(archive, seri);
		scene2.layers.Serialize(archive, seri);
		scene2.transforms.Serialize(archive, seri);
		scene2.prev_transforms.Serialize(archive, seri);
		scene2.hierarchy.Serialize(archive, seri);
		scene2.materials.Serialize(archive, seri);
		scene2.meshes.Serialize(archive, seri);
		scene2.impostors.Serialize(archive, seri);
		scene2.objects.Serialize(archive, seri);
		scene2.aabb_objects.Serialize(archive, seri);
		scene2.rigidbodies.Serialize(archive, seri);
		scene2.softbodies.Serialize(archive, seri);
		scene2.armatures.Serialize(archive, seri);
		scene2.lights.Serialize(archive, seri);
		scene2.aabb_lights.Serialize(archive, seri);
		scene2.cameras.Serialize(archive, seri);
		scene2.probes.Serialize(archive, seri);
		scene2.aabb_probes.Serialize(archive, seri);
		scene2.forces.Serialize(archive, seri);
		scene2.decals.Serialize(archive, seri);
		scene2.aabb_decals.Serialize(archive, seri);
		scene2.animations.Serialize(archive, seri);
		scene2.emitters.Serialize(archive, seri);
		scene2.hairs.Serialize(archive, seri);
		scene2.weathers.Serialize(archive, seri);
		if (archive.GetVersion() >= 30)
		{
			scene2.sounds.Serialize(archive, seri);
		}
		if (archive.GetVersion() >= 37)
		{
			scene2.inverse_kinematics.Serialize(archive, seri);
		}
		if (archive.GetVersion() >= 38)
		{
			scene2.springs.Serialize(archive, seri);
		}
		if (archive.GetVersion() >= 46)
		{
			scene2.animation_datas.Serialize(archive, seri);
		}
		WickedCall_LoadProbeStep(); // the components read

		//PE: create new root:
		root = CreateEntity();
		scene2.transforms.Create(root);
		scene2.layers.Create(root).layerMask = ~0;

		//PE: Parent all unparented transforms to new root entity
		for (size_t i = 0; i < scene2.transforms.GetCount() - 1; ++i) // GetCount() - 1 because the last added was the "root"
		{
			Entity entity = scene2.transforms.GetEntity(i);
			if (!scene2.hierarchy.Contains(entity))
			{
				scene2.Component_Attach(entity, root);
			}
		}
		//PE: The root component is transformed, scene is updated:
		scene2.transforms.GetComponent(root)->MatrixTransform(transformMatrix);
		scene2.Update(0);
		WickedCall_LoadProbeStep(); // the temporary scene updated

		if (!attached)
		{
			//PE: In this case, we don't care about the root anymore, so delete it. This will simplify overall hierarchy
			scene2.Component_DetachChildren(root);
			scene2.Entity_Remove(root);
			root = INVALID_ENTITY;
		}

		//PE: Support _e_ here for all materials.
		for (int i = 0; i < scene2.materials.GetCount(); i++)
		{
			for (int a = 0; a <= MaterialComponent::EMISSIVEMAP; a++)
			{
				// GG: a particle emitter's emissive map too (wiEmittedParticle::Draw binds it); other materials as before
				if (a == MaterialComponent::EMISSIVEMAP && !scene2.emitters.Contains(scene2.materials.GetEntity(i))) continue;
				if (scene2.materials[i].textures[a].name.size() > 0)
				{
					if (!scene2.materials[i].textures[a].resource)
					{
						scene2.materials[i].textures[a].resource = WickedCall_LoadImage(scene2.materials[i].textures[a].name);
					}
				}
			}
		}
	}

	//PE: Fix for GG moved enums
	if (pestrcasestr(filename, ".wiscene"))
	{
		for (int i = 0; i < scene2.materials.GetCount(); i++)
		{
			if (scene2.materials[i].userBlendMode == BLENDMODE_PREMULTIPLIED)
				scene2.materials[i].userBlendMode = BLENDMODE_MULTIPLY;
			if (scene2.materials[i].userBlendMode == BLENDMODE_ALPHA)
				scene2.materials[i].userBlendMode = BLENDMODE_ADDITIVE;
			if (scene2.materials[i].userBlendMode == BLENDMODE_FORCEDEPTH)
				scene2.materials[i].userBlendMode = BLENDMODE_PREMULTIPLIED;
			if (scene2.materials[i].userBlendMode == BLENDMODE_ALPHANOZ)
				scene2.materials[i].userBlendMode = BLENDMODE_ALPHA;
			scene2.materials[i].SetDirty();
		}
	}

	if (changename && changenameto)
	{
		for (int i = 0; i < scene2.names.GetCount(); i++)
		{
			if (stricmp(scene2.names[i].name.c_str(), changename) == 0)
			{
				scene2.names[i].name = changenameto;
			}
		}
	}
	
	return root;
}
uint32_t WickedCall_LoadWiScene(char* filename, bool attached, char* changename, char* changenameto)
{
#ifdef OPTICK_ENABLE
	OPTICK_EVENT();
#endif

	g_iLoadProbeSteps = 0;
	LARGE_INTEGER probeStart, probeEnd, probeFreq;
	QueryPerformanceCounter(&probeStart);
	WickedCall_LoadProbeStep();

	Entity root;
	{
		Scene scene2;
		root = WickedCall_LoadWiSceneDirect(scene2, filename, attached, changename, changenameto);
		WickedCall_LoadProbeStep(); // the file's serializers gone (their jobs waited)
		GetScene().Merge(scene2);
		WickedCall_LoadProbeStep(); // merged
	}
	WickedCall_LoadProbeStep(); // the temporary scene freed

	if (g_iLoadProbeLoads > 0 && g_iLoadProbeSteps == 7)
	{
		QueryPerformanceCounter(&probeEnd);
		QueryPerformanceFrequency(&probeFreq);
		void timestampactivity(int i, char* desc_s);
		const int* kb = g_iLoadProbeKB;
		const char* pName = strlen(filename) > 70 ? filename + strlen(filename) - 70 : filename;
		char pLog[512];
		sprintf_s(pLog, "Load probe: ...%s in %.1f ms, committed %d MB (%+.1f since the last load): read %+.1f, components %+.1f, scene update %+.1f, serializers gone %+.1f, merged %+.1f, temporary scene freed %+.1f",
			pName, (double)(probeEnd.QuadPart - probeStart.QuadPart) * 1000.0 / (double)probeFreq.QuadPart, kb[6] / 1024,
			(kb[0] - g_iLoadProbeLastKB) / 1024.0, (kb[1] - kb[0]) / 1024.0, (kb[2] - kb[1]) / 1024.0, (kb[3] - kb[2]) / 1024.0,
			(kb[4] - kb[3]) / 1024.0, (kb[5] - kb[4]) / 1024.0, (kb[6] - kb[5]) / 1024.0);
		timestampactivity(0, pLog);
		g_iLoadProbeLastKB = kb[6];
		g_iLoadProbeLoads--;
	}
	return root;
}

uint32_t WickedCall_LoadWPE(char* filename)
{
	Scene& scene = wiScene::GetScene();
	uint32_t root = 0;
	uint32_t count_before = scene.emitters.GetCount();

	char path[MAX_PATH];
	strcpy(path, filename);
	GG_GetRealPath(path, 0);

	WickedCall_LoadWiScene(path, false, NULL, NULL);
	uint32_t count_after = scene.emitters.GetCount();
	if (count_before != count_after)
	{
		Entity emitter = scene.emitters.GetEntity(scene.emitters.GetCount() - 1);
		if (scene.emitters.GetCount() > 0)
		{
			HierarchyComponent* hier = scene.hierarchy.GetComponent(emitter);
			if (hier)
			{
				root = hier->parentID;
			}
		}
		wiEmittedParticle* ec = scene.emitters.GetComponent(emitter);
		if (ec)
		{
			ec->Restart();
			ec->SetVisible(false);
		}
	}
	return root;
}

//iAction = 1 Burst all. 2 = Pause. - 3 = Resume. - 4 = Restart - 5 - visible - 6 = not visible. - 7 = pause emit - 8 = resume emit
void WickedCall_PerformEmitterAction(int iAction, uint32_t emitter_root)
{

	Scene& scene = wiScene::GetScene();

	//PE: Scan emitters.
	for (int i = 0; i < scene.emitters.GetCount(); i++)
	{
		Entity emitter = scene.emitters.GetEntity(i);
		HierarchyComponent* hier = scene.hierarchy.GetComponent(emitter);
		if (hier)
		{
			if (hier->parentID == emitter_root)
			{
				wiEmittedParticle* ec = scene.emitters.GetComponent(emitter);
				switch (iAction)
				{
					case 1:
					{
						ec->Burst(0);
						break;
					}
					case 2:
					{
						ec->SetPaused(true);
						break;
					}
					case 3:
					{
						ec->SetPaused(false);
						break;
					}
					case 4:
					{
						ec->Restart();
						break;
					}
					case 5:
					{
						ec->SetVisible(true);
						break;
					}
					case 6:
					{
						ec->SetVisible(false);
						break;
					}
					case 7:
					{
						ec->SetEmitPaused(true);
						break;
					}
					case 8:
					{
						ec->SetEmitPaused(false);
						break;
					}
				}
			}
		}
	}
}

// SetGamePaused: hold every running emitter still (its particles are still drawn), then release only those it held
void WickedCall_PauseEmitters(bool bPause)
{
	static std::vector<Entity> heldEmitters;
	Scene& scene = wiScene::GetScene();
	if (bPause)
	{
		heldEmitters.clear();
		for (size_t i = 0; i < scene.emitters.GetCount(); i++)
		{
			wiEmittedParticle& ec = scene.emitters[i];
			if (!ec.IsPaused())
			{
				ec.SetPaused(true);
				heldEmitters.push_back(scene.emitters.GetEntity(i));
			}
		}
	}
	else
	{
		for (size_t i = 0; i < heldEmitters.size(); i++)
		{
			wiEmittedParticle* ec = scene.emitters.GetComponent(heldEmitters[i]);
			if (ec) ec->SetPaused(false);
		}
		heldEmitters.clear();
	}
}

bool WickedCall_ParticleEffectPositionRotation(uint32_t root, float fX, float fY, float fZ, float fXa, float fYa, float fZa)
{
	Scene& scene = wiScene::GetScene();
	TransformComponent* root_tranform = scene.transforms.GetComponent(root);
	if (root_tranform)
	{
		root_tranform->ClearTransform();

		float rotationRadiansX = fXa * (XM_PI / 180.0f);
		float rotationRadiansY = fYa * (XM_PI / 180.0f);
		float rotationRadiansZ = fZa * (XM_PI / 180.0f);
		XMFLOAT3 rot = { rotationRadiansX ,rotationRadiansY ,rotationRadiansZ }; //PE: 0 - XM_2PI
		root_tranform->RotateRollPitchYaw(rot);

		root_tranform->Translate(XMFLOAT3(fX, fY, fZ));
		root_tranform->UpdateTransform();
		return true;
	}
	return false;
}

bool WickedCall_ParticleEffectPosition(uint32_t root, float fX, float fY, float fZ)
{
	Scene& scene = wiScene::GetScene();
	TransformComponent* root_tranform = scene.transforms.GetComponent(root);
	if (root_tranform)
	{
		root_tranform->ClearTransform();
		root_tranform->Translate(XMFLOAT3(fX, fY, fZ));
		root_tranform->UpdateTransform();
		return true;
	}
	return false;
}

//#define WPEDebug
void WickedCall_UpdateEmitters(void)
{
#ifdef OPTICK_ENABLE
	OPTICK_EVENT();
#endif

	//PE: Scan emitters.
	std::vector< uint32_t> parent_used;
	parent_used.clear();
	Scene& scene = wiScene::GetScene();
	for (int i = 0; i < scene.emitters.GetCount(); i++)
	{
		Entity emitter = scene.emitters.GetEntity(i);
		wiEmittedParticle* ec = scene.emitters.GetComponent(emitter);

#ifdef WPEDebug
		if (ec && ec->IsVolumeEnabled())
		{
			XMFLOAT4X4 hoverBox;
			wiScene::TransformComponent* pTransform = wiScene::GetScene().transforms.GetComponent(emitter);
			if (pTransform)
			{
				if (1)
				{
					AABB aabb;
					XMFLOAT3 pos = pTransform->GetPosition();

					XMFLOAT3 sca = pTransform->GetScale();
					aabb._min = XMFLOAT3(pos.x - sca.x, pos.y, pos.z - sca.z);
					aabb._max = XMFLOAT3(pos.x + sca.x, pos.y + sca.y, pos.z + sca.z);

					XMStoreFloat4x4(&hoverBox, aabb.getAsBoxMatrix()); // *pTransform->GetLocalMatrix());
					XMVECTOR S, R, T;
					XMMatrixDecompose(&S, &R, &T, XMLoadFloat4x4(&hoverBox));

					//XMVECTOR R_local = XMLoadFloat4(&root_tranform->rotation_local);
					XMVECTOR R_local = XMLoadFloat4(&pTransform->rotation_local);
					XMStoreFloat4x4(&hoverBox,
						XMMatrixScalingFromVector(S) *
						XMMatrixRotationQuaternion(R_local) *
						XMMatrixTranslationFromVector(T));

					wiRenderer::DrawBox(hoverBox, XMFLOAT4(1.0f, 1.0f, 0.0f, 1.0f));
				}
			}
		}
#endif

		//PE: If bFollowCamera , find InDoor , OutDoor , UnderWater.
		//PE: bFindFloor ONLY if ec->bFollowCamera
		if (ec && (ec->bFindFloor || ec->bFollowCamera))
		{
			HierarchyComponent* hier = scene.hierarchy.GetComponent(emitter);
			if (hier)
			{
				if (hier->parentID != wiECS::INVALID_ENTITY)
				{
					bool bAlreadySet = false;
					for (int a = 0; a > parent_used.size(); a++)
					{
						if (parent_used[a] == hier->parentID)
						{
							bAlreadySet = true;
							break;
						}
					}
					if (!bAlreadySet)
					{
						parent_used.push_back(hier->parentID);
						TransformComponent* root_tranform = scene.transforms.GetComponent(hier->parentID);
						if (root_tranform)
						{

							if (ec->bFollowCamera)
							{
								float fX, fY, fZ;
								fX = CameraPositionX();
								//PE: PlayerHeight might have to be removed in GGM
								fY = CameraPositionY(); // -PlayerHeight;
								fZ = CameraPositionZ();
								root_tranform->ClearTransform();
								root_tranform->Translate(XMFLOAT3(fX, fY, fZ));
								root_tranform->UpdateTransform();
							}
							if (ec->bFindFloor && ec->bFollowCamera)
							{
								float fX = root_tranform->GetPosition().x;
								float fZ = root_tranform->GetPosition().z;
								float height = BT_GetGroundHeight(t.terrain.TerrainID, CameraPositionX(), CameraPositionZ());
								root_tranform->ClearTransform();
								root_tranform->Translate(XMFLOAT3(fX, height, fZ));
								root_tranform->UpdateTransform();
							}
						}
					}
				}
			}
		}
	}
}

uint32_t WickedCall_CreateEmitter(std::string& name, float posX, float posY, float posZ, uint32_t proot)
{
	XMFLOAT3 position = { posX , posY, posZ };

	//wiScene::Scene& scene = wiScene::GetScene();
	Scene scene;
	XMMATRIX& transformMatrix = XMMatrixIdentity();

	//PE: Create emitter.
	Entity entity = CreateEntity();

	scene.names.Create(entity) = name;
	scene.emitters.Create(entity).count = 10;

	wiEmittedParticle* ec;
	ec = scene.emitters.GetComponent(entity);
	ec->count = 40;
	ec->life = 2.5f;
	ec->size = 2;
	ec->gravity = XMFLOAT3(0, 9, 0);

	TransformComponent& transform = scene.transforms.Create(entity);
	transform.ClearTransform();
	transform.Translate(position);
	transform.Scale(XMFLOAT3(3, 1, 3));
	transform.UpdateTransform();

	scene.materials.Create(entity).userBlendMode = BLENDMODE_ADDITIVE; // BLENDMODE_ALPHA;

	//PE: Create root.
	Entity root;
	bool bUsePrevRoot = false;
	if (proot > 0)
	{
		root = proot;
		bUsePrevRoot = true;
	}
	else
	{
		root = CreateEntity();
		scene.transforms.Create(root);
		scene.layers.Create(root).layerMask = ~0;
	}

	if (!bUsePrevRoot)
	{
		//PE: Parent all unparented transforms to new root entity
		for (size_t i = 0; i < scene.transforms.GetCount() - 1; ++i) // GetCount() - 1 because the last added was the "root"
		{
			Entity entity = scene.transforms.GetEntity(i);
			if (!scene.hierarchy.Contains(entity))
			{
				scene.Component_Attach(entity, root);
			}
		}
		//PE: The root component is transformed, scene is updated:
		scene.transforms.GetComponent(root)->MatrixTransform(transformMatrix);
		scene.Update(0);
	}
	GetScene().Merge(scene);

	//PE: Find name;
	wiScene::Scene& sceneR = wiScene::GetScene();

	for (int i = 0; i < sceneR.emitters.GetCount(); i++)
	{

		Entity emitter = sceneR.emitters.GetEntity(i);
		Entity text = sceneR.names.GetIndex(emitter);
		if (text > 0)
		{
			if (sceneR.names[text].name == name)
			{
				entity = emitter;
				break;
			}
		}
	}

	if (bUsePrevRoot)
	{
		sceneR.Component_Attach(entity, root);
		wiScene::TransformComponent* pTransform = wiScene::GetScene().transforms.GetComponent(entity);
		pTransform->ClearTransform();
		pTransform->Translate(position);
		pTransform->UpdateTransform();
	}

	return entity;
}

uint32_t GetVisibleWEmitters( void )
{
	uint32_t total_visible = 0;
	Scene& scene = wiScene::GetScene();
	for (int i = 0; i < scene.emitters.GetCount(); i++)
	{
		Entity emitter = scene.emitters.GetEntity(i);
		wiEmittedParticle& ec = scene.emitters[i];
		if (!ec.IsVisible())
			continue;
		if (!ec.IsActive())
			continue;
		total_visible++;
	}
	return total_visible;
}

#endif


void WickedCall_SetShaderParameter(int obj, int parameter , float value)
{
	sObject* GetObjectData(int iID);
	sObject* pObject = GetObjectData(obj);
	if (pObject)
	{
		for (int i = 0; i < pObject->iMeshCount; i++)
		{
			sMesh* mesh = pObject->ppMeshList[i];

			if (mesh)
			{
				wiScene::MeshComponent* meshComponent = wiScene::GetScene().meshes.GetComponent(mesh->wickedmeshindex);

				if (meshComponent)
				{
					// get material settings from mesh material or WEMaterial
					uint64_t materialEntity = meshComponent->subsets[0].materialID;
					wiScene::MaterialComponent* pMeshMaterial = wiScene::GetScene().materials.GetComponent(materialEntity);
					if (pMeshMaterial->customShaderID >= 0)
					{
						bool bChanged = false;
						if (parameter == 1)
						{
							if (value != pMeshMaterial->customShaderParam1)
							{
								pMeshMaterial->customShaderParam1 = value;
								bChanged = true;
							}
						}
						if (parameter == 2)
						{
							if (value != pMeshMaterial->customShaderParam2)
							{
								pMeshMaterial->customShaderParam2 = value;
								bChanged = true;
							}
						}
						if (parameter == 3)
						{
							if (value != pMeshMaterial->customShaderParam3)
							{
								pMeshMaterial->customShaderParam3 = value;
								bChanged = true;
							}
						}
						if (parameter == 4)
						{
							if (value != pMeshMaterial->customShaderParam4)
							{
								pMeshMaterial->customShaderParam4 = value;
								bChanged = true;
							}
						}
						if (parameter == 5)
						{
							if (value != pMeshMaterial->customShaderParam5)
							{
								pMeshMaterial->customShaderParam5 = value;
								bChanged = true;
							}
						}
						if (parameter == 6)
						{
							if (value != pMeshMaterial->customShaderParam6)
							{
								pMeshMaterial->customShaderParam6 = value;
								bChanged = true;
							}
						}
						if (parameter == 7)
						{
							if (value != pMeshMaterial->customShaderParam7)
							{
								pMeshMaterial->customShaderParam7 = value;
								bChanged = true;
							}
						}
						if(bChanged)
							pMeshMaterial->SetDirty();

					}
				}
			}
		}

	}

}

// GG: river water surfaces (the spline tool)

// a 32 bit RGBA DDS with its mip chain, made in memory
static void WickedCall_WaterDDS(std::vector<uint8_t>& out, uint32_t size, const std::vector<std::vector<uint8_t>>& mips)
{
	uint32_t header[32] = {};
	header[0] = 0x20534444; // 'DDS '
	header[1] = 124; // header size
	header[2] = 0x1 | 0x2 | 0x4 | 0x8 | 0x1000 | 0x20000; // caps, height, width, pitch, pixel format, mip count
	header[3] = size;
	header[4] = size;
	header[5] = size * 4;
	header[7] = (uint32_t)mips.size();
	header[19] = 32; // pixel format size
	header[20] = 0x40 | 0x1; // RGB with alpha
	header[22] = 32;
	header[23] = 0x000000ff;
	header[24] = 0x0000ff00;
	header[25] = 0x00ff0000;
	header[26] = 0xff000000;
	header[27] = 0x1000 | 0x400000 | 0x8; // texture, mipmap, complex
	out.assign((const uint8_t*)header, (const uint8_t*)header + sizeof(header));
	for (const std::vector<uint8_t>& mip : mips) out.insert(out.end(), mip.begin(), mip.end());
}

// a tiling water normal map: waves of whole cycles across the tile with tiling noise over them, its mips the averaged normals
static std::shared_ptr<wiResource> WickedCall_WaterNormalMap()
{
	static std::shared_ptr<wiResource> resource;
	if (resource) return resource;
	const int N = 256;
	std::vector<float> height(N * N, 0.0f);
	const int waves[6][2] = { {1, 2}, {3, -1}, {-2, 5}, {6, 3}, {-7, 4}, {9, -8} };
	const float phase[6] = { 0.3f, 1.7f, 4.1f, 2.6f, 5.3f, 0.9f };
	const float amp[6] = { 1.0f, 0.8f, 0.55f, 0.4f, 0.3f, 0.2f };
	for (int y = 0; y < N; y++)
	{
		for (int x = 0; x < N; x++)
		{
			float h = 0;
			for (int w = 0; w < 6; w++) h += amp[w] * sinf(6.2831853f * (waves[w][0] * x + waves[w][1] * y) / N + phase[w]);
			height[y * N + x] = h;
		}
	}
	// tiling value noise: lattices of 8, 16 and 32 cells, smoothly interpolated
	uint32_t seed = 0x9e3779b9;
	auto rnd = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (seed & 0xffff) / 65535.0f; };
	for (int cells = 8; cells <= 32; cells *= 2)
	{
		std::vector<float> lattice(cells * cells);
		for (float& v : lattice) v = rnd() * 2.0f - 1.0f;
		const float strength = 0.5f * 8.0f / cells;
		for (int y = 0; y < N; y++)
		{
			for (int x = 0; x < N; x++)
			{
				const float fx = (float)x * cells / N, fy = (float)y * cells / N;
				const int x0 = (int)fx, y0 = (int)fy;
				float tx = fx - x0, ty = fy - y0;
				tx = tx * tx * (3 - 2 * tx);
				ty = ty * ty * (3 - 2 * ty);
				const float a = lattice[(y0 % cells) * cells + (x0 % cells)], b = lattice[(y0 % cells) * cells + ((x0 + 1) % cells)];
				const float c = lattice[((y0 + 1) % cells) * cells + (x0 % cells)], e = lattice[((y0 + 1) % cells) * cells + ((x0 + 1) % cells)];
				height[y * N + x] += strength * ((a + (b - a) * tx) + ((c + (e - c) * tx) - (a + (b - a) * tx)) * ty);
			}
		}
	}
	// normals from the slopes, the mips averaged from them
	std::vector<XMFLOAT3> normals(N * N);
	const float strength = 1.5f; // the slope scale: typical slopes of 0.3 to 0.5
	for (int y = 0; y < N; y++)
	{
		for (int x = 0; x < N; x++)
		{
			const float dx = height[y * N + (x + 1) % N] - height[y * N + (x + N - 1) % N];
			const float dy = height[((y + 1) % N) * N + x] - height[((y + N - 1) % N) * N + x];
			XMVECTOR n = XMVector3Normalize(XMVectorSet(-dx * strength, -dy * strength, 1.0f, 0.0f));
			XMStoreFloat3(&normals[y * N + x], n);
		}
	}
	std::vector<std::vector<uint8_t>> mips;
	int size = N;
	while (true)
	{
		std::vector<uint8_t> mip(size * size * 4);
		for (int i = 0; i < size * size; i++)
		{
			mip[i * 4 + 0] = (uint8_t)((normals[i].x * 0.5f + 0.5f) * 255.0f + 0.5f);
			mip[i * 4 + 1] = (uint8_t)((normals[i].y * 0.5f + 0.5f) * 255.0f + 0.5f);
			mip[i * 4 + 2] = (uint8_t)((normals[i].z * 0.5f + 0.5f) * 255.0f + 0.5f);
			mip[i * 4 + 3] = 255;
		}
		mips.push_back(mip);
		if (size == 1) break;
		const int half = size / 2;
		std::vector<XMFLOAT3> smaller(half * half);
		for (int y = 0; y < half; y++)
		{
			for (int x = 0; x < half; x++)
			{
				XMVECTOR sum = XMLoadFloat3(&normals[(y * 2) * size + x * 2]) + XMLoadFloat3(&normals[(y * 2) * size + x * 2 + 1])
					+ XMLoadFloat3(&normals[(y * 2 + 1) * size + x * 2]) + XMLoadFloat3(&normals[(y * 2 + 1) * size + x * 2 + 1]);
				XMStoreFloat3(&smaller[y * half + x], XMVector3Normalize(sum));
			}
		}
		normals.swap(smaller);
		size = half;
	}
	std::vector<uint8_t> dds;
	WickedCall_WaterDDS(dds, N, mips);
	resource = wiResourceManager::Load("gg_river_water_normal.dds", wiResourceManager::EMPTY, dds.data(), dds.size());
	return resource;
}

// a tiling foam texture: clusters of bubbles (the nearest of jittered points, at two scales) over tiling noise
static std::shared_ptr<wiResource> WickedCall_WaterFoamMap()
{
	static std::shared_ptr<wiResource> resource;
	if (resource) return resource;
	const int N = 256;
	uint32_t seed = 0x2545f491;
	auto rnd = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (seed & 0xffff) / 65535.0f; };
	std::vector<float> value(N * N, 0.0f);
	for (int cells = 6; cells <= 18; cells *= 3)
	{
		std::vector<float> px(cells * cells), py(cells * cells);
		for (int i = 0; i < cells * cells; i++) { px[i] = rnd(); py[i] = rnd(); }
		const float weight = cells == 6 ? 0.45f : 0.35f;
		for (int y = 0; y < N; y++)
		{
			for (int x = 0; x < N; x++)
			{
				const float fx = (float)x * cells / N, fy = (float)y * cells / N;
				const int cx = (int)fx, cy = (int)fy;
				float nearest = 9.0f;
				for (int oy = -1; oy <= 1; oy++)
				{
					for (int ox = -1; ox <= 1; ox++)
					{
						const int gx = cx + ox, gy = cy + oy;
						const int k = ((gy + cells) % cells) * cells + ((gx + cells) % cells);
						const float dx = gx + px[k] - fx, dy = gy + py[k] - fy;
						nearest = std::min(nearest, dx * dx + dy * dy);
					}
				}
				value[y * N + x] += weight * std::max(0.0f, 1.0f - sqrtf(nearest) * 1.3f);
			}
		}
	}
	for (int cells = 8; cells <= 64; cells *= 2)
	{
		std::vector<float> lattice(cells * cells);
		for (float& v : lattice) v = rnd();
		const float weight = 0.2f * 8.0f / cells;
		for (int y = 0; y < N; y++)
		{
			for (int x = 0; x < N; x++)
			{
				const float fx = (float)x * cells / N, fy = (float)y * cells / N;
				const int x0 = (int)fx, y0 = (int)fy;
				float tx = fx - x0, ty = fy - y0;
				tx = tx * tx * (3 - 2 * tx);
				ty = ty * ty * (3 - 2 * ty);
				const float a = lattice[(y0 % cells) * cells + (x0 % cells)], b = lattice[(y0 % cells) * cells + ((x0 + 1) % cells)];
				const float c = lattice[((y0 + 1) % cells) * cells + (x0 % cells)], e = lattice[((y0 + 1) % cells) * cells + ((x0 + 1) % cells)];
				value[y * N + x] += weight * ((a + (b - a) * tx) + ((c + (e - c) * tx) - (a + (b - a) * tx)) * ty);
			}
		}
	}
	float lo = 1e9f, hi = -1e9f;
	for (float v : value) { lo = std::min(lo, v); hi = std::max(hi, v); }
	std::vector<std::vector<uint8_t>> mips;
	int size = N;
	std::vector<float> level = value;
	while (true)
	{
		std::vector<uint8_t> mip(size * size * 4);
		for (int i = 0; i < size * size; i++)
		{
			const uint8_t g = (uint8_t)(std::min(1.0f, std::max(0.0f, (level[i] - lo) / std::max(0.001f, hi - lo))) * 255.0f + 0.5f);
			mip[i * 4 + 0] = g; mip[i * 4 + 1] = g; mip[i * 4 + 2] = g; mip[i * 4 + 3] = 255;
		}
		mips.push_back(mip);
		if (size == 1) break;
		const int half = size / 2;
		std::vector<float> smaller(half * half);
		for (int y = 0; y < half; y++)
			for (int x = 0; x < half; x++)
				smaller[y * half + x] = 0.25f * (level[(y * 2) * size + x * 2] + level[(y * 2) * size + x * 2 + 1] + level[(y * 2 + 1) * size + x * 2] + level[(y * 2 + 1) * size + x * 2 + 1]);
		level.swap(smaller);
		size = half;
	}
	std::vector<uint8_t> dds;
	WickedCall_WaterDDS(dds, N, mips);
	resource = wiResourceManager::Load("gg_river_water_foam.dds", wiResourceManager::EMPTY, dds.data(), dds.size());
	return resource;
}

// a white colour map, so the water's colour is the material's
static std::shared_ptr<wiResource> WickedCall_WaterColourMap()
{
	static std::shared_ptr<wiResource> resource;
	if (resource) return resource;
	std::vector<std::vector<uint8_t>> mips;
	for (int size = 4; size >= 1; size /= 2) mips.push_back(std::vector<uint8_t>(size * size * 4, 255));
	std::vector<uint8_t> dds;
	WickedCall_WaterDDS(dds, 4, mips);
	resource = wiResourceManager::Load("gg_river_water_colour.dds", wiResourceManager::EMPTY, dds.data(), dds.size());
	return resource;
}

struct WickedCallWaterSurface
{
	wiECS::Entity mesh = wiECS::INVALID_ENTITY;
	wiECS::Entity material = wiECS::INVALID_ENTITY;
};
static std::unordered_map<uint64_t, WickedCallWaterSurface> g_WickedCallWaterSurfaces;

static void WickedCall_ApplyWaterLook(MaterialComponent& material, const WickedCallWaterLook& look)
{
	material.baseColor = XMFLOAT4(look.r, look.g, look.b, look.a);
	material.metalness = 0.0f;
	material.roughness = 0.05f;
	material.reflectance = 0.04f;
	material.userBlendMode = BLENDMODE_ALPHA;
	material.customShaderID = -1;
	bool bRiverWater = false;
	const std::vector<wiRenderer::CustomShader>& shaders = wiRenderer::GetCustomShaders();
	for (size_t i = 0; i < shaders.size(); i++)
	{
		if (shaders[i].name == "River Water" && shaders[i].bActive) { material.customShaderID = (int)i; bRiverWater = true; break; }
	}
	for (size_t i = 0; i < shaders.size() && material.customShaderID < 0; i++)
	{
		if (shaders[i].name == "Water Object" && shaders[i].bActive) material.customShaderID = (int)i;
	}
	material.customShaderParam1 = look.uvScale;
	material.customShaderParam2 = look.speed;
	material.customShaderParam3 = look.distortion;
	material.customShaderParam4 = look.direction;
	material.customShaderParam5 = look.scroll;
	material.customShaderParam6 = look.foam;
	material.customShaderParam7 = look.texScale;
	if (bRiverWater)
	{
		// the water fog in place of the colour map's scroll and scale, its minimum amount in the colour's alpha
		material.customShaderParam5 = look.fogMin;
		material.customShaderParam7 = look.fogMax;
		material.baseColor.w = look.fogMinAmount;
	}
	material.SetDirty();
}

uint64_t WickedCall_CreateWaterSurface(const float* pPositions, const float* pUVs, uint32_t vertCount, const uint32_t* pIndices, uint32_t indexCount, const WickedCallWaterLook& look, const float* pUVs2)
{
	if (vertCount == 0 || indexCount == 0) return 0;
	Scene& scene = wiScene::GetScene();
	WickedCallWaterSurface surface;
	surface.material = scene.Entity_CreateMaterial("ggriverwater_material");
	MaterialComponent& material = *scene.materials.GetComponent(surface.material);
	// with River Water the colour map is its foam (the colour is the material's)
	bool bRiverWater = false;
	for (const wiRenderer::CustomShader& shader : wiRenderer::GetCustomShaders()) if (shader.name == "River Water" && shader.bActive) bRiverWater = true;
	material.textures[MaterialComponent::BASECOLORMAP].name = bRiverWater ? "gg_river_water_foam.dds" : "gg_river_water_colour.dds";
	material.textures[MaterialComponent::BASECOLORMAP].resource = bRiverWater ? WickedCall_WaterFoamMap() : WickedCall_WaterColourMap();
	material.textures[MaterialComponent::NORMALMAP].name = "gg_river_water_normal.dds";
	material.textures[MaterialComponent::NORMALMAP].resource = WickedCall_WaterNormalMap();
	WickedCall_ApplyWaterLook(material, look);

	wiECS::Entity objectEntity = scene.Entity_CreateObject("ggriverwater");
	surface.mesh = scene.Entity_CreateMesh("ggriverwater_mesh");
	ObjectComponent& object = *scene.objects.GetComponent(objectEntity);
	MeshComponent& mesh = *scene.meshes.GetComponent(surface.mesh);
	object.meshID = surface.mesh;
	object.SetCastShadow(false);
	mesh.subsets.push_back(MeshComponent::MeshSubset());
	mesh.subsets.back().materialID = surface.material;
	mesh.subsets.back().indexOffset = 0;
	mesh.vertex_positions.resize(vertCount);
	mesh.vertex_normals.resize(vertCount);
	mesh.vertex_uvset_0.resize(vertCount);
	for (uint32_t i = 0; i < vertCount; i++)
	{
		mesh.vertex_positions[i] = XMFLOAT3(pPositions[i * 3 + 0], pPositions[i * 3 + 1], pPositions[i * 3 + 2]);
		mesh.vertex_normals[i] = XMFLOAT3(0.0f, 1.0f, 0.0f);
		mesh.vertex_uvset_0[i] = XMFLOAT2(pUVs[i * 2 + 0], pUVs[i * 2 + 1]);
	}
	if (pUVs2)
	{
		mesh.vertex_uvset_1.resize(vertCount);
		for (uint32_t i = 0; i < vertCount; i++) mesh.vertex_uvset_1[i] = XMFLOAT2(pUVs2[i * 2 + 0], pUVs2[i * 2 + 1]);
	}
	mesh.indices.assign(pIndices, pIndices + indexCount);
	mesh.subsets.back().indexCount = indexCount;
	mesh.CreateRenderData();

	g_WickedCallWaterSurfaces[(uint64_t)objectEntity] = surface;
	return (uint64_t)objectEntity;
}

void WickedCall_SetWaterSurfaceLook(uint64_t entity, const WickedCallWaterLook& look)
{
	auto it = g_WickedCallWaterSurfaces.find(entity);
	if (it == g_WickedCallWaterSurfaces.end()) return;
	MaterialComponent* pMaterial = wiScene::GetScene().materials.GetComponent(it->second.material);
	if (pMaterial) WickedCall_ApplyWaterLook(*pMaterial, look);
}

void WickedCall_DeleteWaterSurface(uint64_t entity)
{
	auto it = g_WickedCallWaterSurfaces.find(entity);
	if (it == g_WickedCallWaterSurfaces.end()) return;
	// only while the entity is still that surface: a level change may have cleared it, and its id may have been reused
	Scene& scene = wiScene::GetScene();
	ObjectComponent* pObject = scene.objects.GetComponent((wiECS::Entity)entity);
	if (pObject && pObject->meshID == it->second.mesh)
	{
		scene.Entity_Remove((wiECS::Entity)entity);
		scene.Entity_Remove(it->second.mesh);
		scene.Entity_Remove(it->second.material);
	}
	g_WickedCallWaterSurfaces.erase(it);
}

// GG: meshes made in code (the spline tool's pavements): an object of one mesh per material (the renderer draws a mesh's
// subsets as its LOD levels, so a second subset was never drawn), the first object standing for them all, and materials
// made from texture files as an entity's are loaded. Each is kept, so a delete only removes what is still that object or
// material (a level change may have cleared them, and their ids may have been reused)
static std::unordered_map<uint64_t, std::vector<std::pair<wiECS::Entity, wiECS::Entity>>> g_WickedCallCodeMeshes;
static std::unordered_map<uint64_t, bool> g_WickedCallCodeMaterials;

uint64_t WickedCall_CreateCodeMaterial(const char* pColour, const char* pNormal, const char* pSurface)
{
	Scene& scene = wiScene::GetScene();
	wiECS::Entity entity = scene.Entity_CreateMaterial("ggcodemesh_material");
	MaterialComponent& material = *scene.materials.GetComponent(entity);
	const char* names[3] = { pColour, pNormal, pSurface };
	const int slots[3] = { MaterialComponent::BASECOLORMAP, MaterialComponent::NORMALMAP, MaterialComponent::SURFACEMAP };
	for (int i = 0; i < 3; i++)
	{
		if (!names[i] || !names[i][0]) continue;
		material.textures[slots[i]].resource = WickedCall_LoadImage(names[i]);
		// named only once loaded, so Wicked never tries the file again itself
		if (material.textures[slots[i]].resource) material.textures[slots[i]].name = names[i];
	}
	// as an entity's: the surface map's roughness and metalness taken whole, else a rough non-metal
	const bool bSurface = material.textures[MaterialComponent::SURFACEMAP].resource != nullptr;
	if (!material.textures[MaterialComponent::BASECOLORMAP].resource) material.baseColor = XMFLOAT4(0.55f, 0.55f, 0.52f, 1.0f);
	material.roughness = bSurface ? 1.0f : 0.8f;
	material.metalness = bSurface ? 1.0f : 0.0f;
	material.reflectance = 0.04f;
	material.SetDirty();
	g_WickedCallCodeMaterials[(uint64_t)entity] = true;
	return (uint64_t)entity;
}

void WickedCall_DeleteCodeMaterial(uint64_t material)
{
	auto it = g_WickedCallCodeMaterials.find(material);
	if (it == g_WickedCallCodeMaterials.end()) return;
	Scene& scene = wiScene::GetScene();
	const NameComponent* pName = scene.names.GetComponent((wiECS::Entity)material);
	if (scene.materials.GetComponent((wiECS::Entity)material) && pName && pName->name == "ggcodemesh_material") scene.Entity_Remove((wiECS::Entity)material);
	g_WickedCallCodeMaterials.erase(it);
}

// positions, normals and uvs per vertex (3, 3 and 2 floats); the indices in runs, one per subset, each drawn with its material
uint64_t WickedCall_CreateCodeMesh(const float* pPositions, const float* pNormals, const float* pUVs, uint32_t vertCount, const uint32_t* pIndices, const uint32_t* pSubsetIndexCounts, const uint64_t* pSubsetMaterials, uint32_t subsetCount, bool bCastShadow)
{
	uint32_t indexCount = 0;
	for (uint32_t i = 0; i < subsetCount; i++) indexCount += pSubsetIndexCounts[i];
	if (vertCount == 0 || indexCount == 0) return 0;
	Scene& scene = wiScene::GetScene();
	std::vector<std::pair<wiECS::Entity, wiECS::Entity>> parts;
	std::vector<uint32_t> remap(vertCount, UINT32_MAX);
	uint32_t offset = 0;
	for (uint32_t i = 0; i < subsetCount; i++)
	{
		const uint32_t* pRun = pIndices + offset;
		const uint32_t count = pSubsetIndexCounts[i];
		offset += count;
		if (count == 0) continue;
		wiECS::Entity objectEntity = scene.Entity_CreateObject("ggcodemesh");
		wiECS::Entity meshEntity = scene.Entity_CreateMesh("ggcodemesh_mesh");
		ObjectComponent& object = *scene.objects.GetComponent(objectEntity);
		MeshComponent& mesh = *scene.meshes.GetComponent(meshEntity);
		object.meshID = meshEntity;
		object.SetCastShadow(bCastShadow);
		// this material's vertices alone, in the order its indices first use them
		mesh.indices.resize(count);
		for (uint32_t k = 0; k < count; k++)
		{
			const uint32_t v = pRun[k];
			if (v >= vertCount) { mesh.indices[k] = 0; continue; }
			if (remap[v] == UINT32_MAX)
			{
				remap[v] = (uint32_t)mesh.vertex_positions.size();
				mesh.vertex_positions.push_back(XMFLOAT3(pPositions[v * 3 + 0], pPositions[v * 3 + 1], pPositions[v * 3 + 2]));
				mesh.vertex_normals.push_back(XMFLOAT3(pNormals[v * 3 + 0], pNormals[v * 3 + 1], pNormals[v * 3 + 2]));
				mesh.vertex_uvset_0.push_back(XMFLOAT2(pUVs[v * 2 + 0], pUVs[v * 2 + 1]));
			}
			mesh.indices[k] = remap[v];
		}
		for (uint32_t k = 0; k < count; k++) if (pRun[k] < vertCount) remap[pRun[k]] = UINT32_MAX;
		mesh.subsets.push_back(MeshComponent::MeshSubset());
		mesh.subsets.back().materialID = (wiECS::Entity)pSubsetMaterials[i];
		mesh.subsets.back().indexOffset = 0;
		mesh.subsets.back().indexCount = count;
		mesh.CreateRenderData();
		parts.push_back(std::make_pair(objectEntity, meshEntity));
	}
	if (parts.empty()) return 0;
	const uint64_t handle = (uint64_t)parts[0].first;
	g_WickedCallCodeMeshes[handle] = std::move(parts);
	return handle;
}

void WickedCall_DeleteCodeMesh(uint64_t entity)
{
	auto it = g_WickedCallCodeMeshes.find(entity);
	if (it == g_WickedCallCodeMeshes.end()) return;
	Scene& scene = wiScene::GetScene();
	for (const auto& part : it->second)
	{
		ObjectComponent* pObject = scene.objects.GetComponent(part.first);
		if (pObject && pObject->meshID == part.second)
		{
			scene.Entity_Remove(part.first);
			scene.Entity_Remove(part.second);
		}
	}
	g_WickedCallCodeMeshes.erase(it);
}

// GG: the emitters marked for half resolution (a layer's wpe_filler_3 bit 8) drawn at it, or at full resolution
void WickedCall_SetParticleHalfResolution(bool bOn)
{
	wiRenderer::SetParticleHalfResolutionEnabled(bOn);
}

bool WickedCall_GetParticleHalfResolution(void)
{
	return wiRenderer::GetParticleHalfResolutionEnabled();
}

// the sun's forward scattering on lit particle layers (0 off)
void WickedCall_SetParticleScatter(float fStrength)
{
	wiRenderer::SetParticleScatter(fStrength);
}

float WickedCall_GetParticleScatter(void)
{
	return wiRenderer::GetParticleScatter();
}

// the texture files a mesh's first material was given (an entity's, as loaded), "" where none
void WickedCall_GetMeshTextureNames(uint64_t meshIndex, std::string& colour, std::string& normal, std::string& surface)
{
	colour = normal = surface = "";
	Scene& scene = wiScene::GetScene();
	const MeshComponent* pMesh = scene.meshes.GetComponent((wiECS::Entity)meshIndex);
	if (!pMesh || pMesh->subsets.empty()) return;
	const MaterialComponent* pMaterial = scene.materials.GetComponent(pMesh->subsets[0].materialID);
	if (!pMaterial) return;
	colour = pMaterial->textures[MaterialComponent::BASECOLORMAP].name;
	normal = pMaterial->textures[MaterialComponent::NORMALMAP].name;
	surface = pMaterial->textures[MaterialComponent::SURFACEMAP].name;
}
