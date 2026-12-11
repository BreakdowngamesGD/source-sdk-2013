//========= Copyright Mod Team, All rights reserved. ==========================//
//
// Purpose: Interactive 3D .mdl preview viewport rendered inside VGUI using
//          menu-model C_BaseAnimating + IVRenderView::Push3DView / PopView.
//          Works both on the main menu (before map load) and in-game.
//
//=============================================================================//

#include "cbase.h"
#include "vgui_model_viewport.h"

#include "c_baseanimating.h"
#include "model_types.h"
#include "engine/ivmodelinfo.h"
#include "engine/ivmodelrender.h"
#include "ivrenderview.h"
#include "view_shared.h"
#include "istudiorender.h"
#include "datacache/imdlcache.h"
#include "filesystem.h"
#include "materialsystem/imaterialsystem.h"
#include "studio.h"
#include "KeyValues.h"

#include <vgui/ISurface.h>
#include <vgui/IInput.h>
#include <vgui/ILocalize.h>
#include <vgui/MouseCode.h>

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

//-----------------------------------------------------------------------------
// Lightweight menu-only C_BaseAnimating wrapper (never registered in world)
//-----------------------------------------------------------------------------
class C_PreviewModelEntity : public C_BaseAnimating
{
public:
	DECLARE_CLASS(C_PreviewModelEntity, C_BaseAnimating);

	C_PreviewModelEntity()
	{
		m_EntClientFlags |= ENTCLIENTFLAG_DONTUSEIK;
		EnableDynamicModels();
		SetRenderMode(kRenderNormal);
		SetRenderColor(255, 255, 255, 255);
	}

	virtual bool IsMenuModel() const { return true; }
	virtual bool ShouldDraw() { return true; }
	virtual void AddEntity(void) {}
	virtual void UpdateIKLocks(float currentTime) {}
	virtual void CalculateIKLocks(float currentTime) {}
	virtual void ControlMouth(CStudioHdr* pStudioHdr) {}
	virtual const Vector& GetRenderOrigin(void) { return vec3_origin; }
	virtual const QAngle& GetRenderAngles(void) { return vec3_angle; }
};

//-----------------------------------------------------------------------------
// Constructor / Destructor
//-----------------------------------------------------------------------------
CModelPreviewViewport::CModelPreviewViewport(vgui::Panel* pParent, const char* pName)
	: BaseClass(pParent, pName)
{
	m_pEntity = NULL;
	m_szModelPath[0] = '\0';
	Q_strncpy(m_szStatusText, "Select an NPC or type to preview its model.", sizeof(m_szStatusText));
	m_bModelLoaded = false;
	m_bModelPending = false;

	m_nSkin = 0;
	m_nSequence = 0;
	m_flCycle = 0.0f;
	m_flLastPaintTime = Plat_FloatTime();

	m_flYaw = 30.0f;
	m_flPitch = 10.0f;
	m_flDistance = 92.0f;
	m_flTargetZ = 38.0f;
	m_flDefaultDistance = 92.0f;
	m_flDefaultTargetZ = 38.0f;
	m_bAutoRotate = true;

	m_bDraggingOrbit = false;
	m_bDraggingZoom = false;
	m_bDraggingPan = false;
	m_nLastCursorX = 0;
	m_nLastCursorY = 0;

	m_hInfoFont = vgui::INVALID_FONT;

	SetPaintBackgroundEnabled(true);
	SetMouseInputEnabled(true);
}

CModelPreviewViewport::~CModelPreviewViewport()
{
	DestroyPreviewEntity();
}

void CModelPreviewViewport::DestroyPreviewEntity()
{
	if (m_pEntity)
	{
		MDLCACHE_CRITICAL_SECTION();
		m_pEntity->InvalidateMdlCache();
		delete m_pEntity;
		m_pEntity = NULL;
	}
	m_bModelLoaded = false;
	m_bModelPending = false;
	m_vecPendingBodygroups.RemoveAll();
}

bool CModelPreviewViewport::SetModelPath(const char* pszModelPath)
{
	char szClean[MODELPACK_MAX_PATH];
	Q_strncpy(szClean, pszModelPath ? pszModelPath : "", sizeof(szClean));
	V_FixSlashes(szClean, '/');

	if ((m_bModelLoaded || m_bModelPending) && !Q_stricmp(m_szModelPath, szClean))
		return true;

	DestroyPreviewEntity();
	Q_strncpy(m_szModelPath, szClean, sizeof(m_szModelPath));

	if (!m_szModelPath[0])
	{
		Q_strncpy(m_szStatusText, "No .mdl path set for this entry.", sizeof(m_szStatusText));
		return false;
	}

	if (g_pFullFileSystem && !g_pFullFileSystem->FileExists(m_szModelPath, "GAME"))
	{
		Q_snprintf(m_szStatusText, sizeof(m_szStatusText), "Missing model file: %s", m_szModelPath);
		return false;
	}

	if (!modelinfo)
	{
		Q_strncpy(m_szStatusText, "ModelInfo interface unavailable.", sizeof(m_szStatusText));
		return false;
	}

	model_t* pModel = const_cast<model_t*>(modelinfo->FindOrLoadModel(m_szModelPath));
	if (!pModel || modelinfo->GetModelType(pModel) != mod_studio)
	{
		Q_snprintf(m_szStatusText, sizeof(m_szStatusText), "Failed to load .mdl: %s", m_szModelPath);
		return false;
	}

	MDLCACHE_CRITICAL_SECTION();

	m_pEntity = new C_PreviewModelEntity();
	m_pEntity->SetModelPointer(pModel);
	m_pEntity->SetAbsOrigin(vec3_origin);
	m_pEntity->SetAbsAngles(vec3_angle);
	m_pEntity->ClearEffects();

	if (m_pEntity->IsDynamicModelLoading())
	{
		m_bModelPending = true;
		m_bModelLoaded = false;
		Q_strncpy(m_szStatusText, "Loading model...", sizeof(m_szStatusText));
		return true;
	}

	CStudioHdr* pHdr = m_pEntity->GetModelPtr();
	if (!pHdr || !pHdr->IsValid())
	{
		DestroyPreviewEntity();
		Q_snprintf(m_szStatusText, sizeof(m_szStatusText), "Invalid studio header: %s", m_szModelPath);
		return false;
	}

	if (!pHdr->SequencesAvailable())
	{
		m_bModelPending = true;
		m_bModelLoaded = false;
		Q_strncpy(m_szStatusText, "Loading model animations...", sizeof(m_szStatusText));
		return true;
	}

	FinalizeLoadedModel();
	return true;
}

void CModelPreviewViewport::FinalizeLoadedModel()
{
	if (!m_pEntity || m_pEntity->IsDynamicModelLoading())
		return;

	MDLCACHE_CRITICAL_SECTION();

	CStudioHdr* pHdr = m_pEntity->GetModelPtr();
	if (!pHdr || !pHdr->IsValid() || !pHdr->SequencesAvailable())
		return;

	m_pEntity->CreateModelInstance();
	m_pEntity->SetRenderMode(kRenderNormal);
	m_pEntity->SetRenderColor(255, 255, 255, 255);

	m_bModelLoaded = true;
	m_bModelPending = false;
	m_szStatusText[0] = '\0';

	// Choose the ragdoll sequence by default if present, then idle fallbacks, otherwise sequence 0
	int nIdleSeq = m_pEntity->LookupSequence("ragdoll");
	if (nIdleSeq < 0)
		nIdleSeq = m_pEntity->LookupSequence("idle_subtle");
	if (nIdleSeq < 0)
		nIdleSeq = m_pEntity->LookupSequence("Idle01");
	if (nIdleSeq < 0)
		nIdleSeq = m_pEntity->LookupSequence("idle_angry");
	if (nIdleSeq < 0)
		nIdleSeq = m_pEntity->LookupSequence("idle");
	if (nIdleSeq < 0)
		nIdleSeq = 0;

	m_nSequence = clamp(nIdleSeq, 0, MAX(0, pHdr->GetNumSeq() - 1));
	m_flCycle = 0.0f;
	m_pEntity->ResetSequence(m_nSequence);
	m_pEntity->SetCycle(0.0f);

	m_nSkin = clamp(m_nSkin, 0, MAX(0, pHdr->numskinfamilies() - 1));
	m_pEntity->m_nSkin = m_nSkin;

	if (m_vecPendingBodygroups.Count() > 0)
	{
		CUtlVector<BodygroupSetting_t> vecCopy;
		vecCopy.AddVectorToTail(m_vecPendingBodygroups);
		m_vecPendingBodygroups.RemoveAll();
		ApplyBodygroupList(vecCopy);
	}

	FrameCameraToModel();
	PostActionSignal(new KeyValues("ModelLoaded"));
}

void CModelPreviewViewport::FrameCameraToModel()
{
	if (!m_bModelLoaded || !m_pEntity || m_pEntity->IsDynamicModelLoading())
		return;

	MDLCACHE_CRITICAL_SECTION();
	CStudioHdr* pHdr = m_pEntity->GetModelPtr();
	if (!pHdr || !pHdr->IsValid())
		return;

	Vector vecMins = pHdr->hull_min();
	Vector vecMaxs = pHdr->hull_max();

	// Fallback if hull bounds are empty
	if ((vecMaxs - vecMins).LengthSqr() < 4.0f)
	{
		vecMins = Vector(-16.0f, -16.0f, 0.0f);
		vecMaxs = Vector(16.0f, 16.0f, 72.0f);
	}

	Vector vecSize = vecMaxs - vecMins;
	float flMaxExtent = MAX(vecSize.z, MAX(vecSize.x, vecSize.y));
	flMaxExtent = MAX(flMaxExtent, 28.0f);

	m_flDefaultTargetZ = (vecMins.z + vecMaxs.z) * 0.5f;
	m_flDefaultDistance = flMaxExtent * 1.45f;

	m_flTargetZ = m_flDefaultTargetZ;
	m_flDistance = m_flDefaultDistance;
	m_flYaw = 30.0f;
	m_flPitch = 10.0f;
}

void CModelPreviewViewport::ResetCamera()
{
	m_flDistance = m_flDefaultDistance;
	m_flTargetZ = m_flDefaultTargetZ;
	m_flYaw = 30.0f;
	m_flPitch = 10.0f;
}

void CModelPreviewViewport::ZoomBy(float flDelta)
{
	m_flDistance = clamp(m_flDistance + flDelta, 18.0f, 650.0f);
}

void CModelPreviewViewport::OrbitBy(float flDeltaYaw, float flDeltaPitch)
{
	m_flYaw += flDeltaYaw;
	if (m_flYaw >= 360.0f) m_flYaw -= 360.0f;
	if (m_flYaw < 0.0f) m_flYaw += 360.0f;
	m_flPitch = clamp(m_flPitch + flDeltaPitch, -75.0f, 80.0f);
}

void CModelPreviewViewport::PanVertical(float flDeltaZ)
{
	m_flTargetZ = clamp(m_flTargetZ + flDeltaZ, -64.0f, 160.0f);
}

void CModelPreviewViewport::SetSkin(int nSkin)
{
	m_nSkin = MAX(0, nSkin);
	if (!m_bModelLoaded || !m_pEntity || m_pEntity->IsDynamicModelLoading())
		return;

	MDLCACHE_CRITICAL_SECTION();
	CStudioHdr* pHdr = m_pEntity->GetModelPtr();
	if (pHdr && pHdr->IsValid())
	{
		int nMaxSkins = MAX(1, pHdr->numskinfamilies());
		m_nSkin = clamp(m_nSkin, 0, nMaxSkins - 1);
		m_pEntity->m_nSkin = m_nSkin;
	}
}

int CModelPreviewViewport::GetSkinCount() const
{
	if (!m_bModelLoaded || !m_pEntity || m_pEntity->IsDynamicModelLoading())
		return 1;

	MDLCACHE_CRITICAL_SECTION();
	CStudioHdr* pHdr = m_pEntity->GetModelPtr();
	if (!pHdr || !pHdr->IsValid())
		return 1;
	return MAX(1, pHdr->numskinfamilies());
}

void CModelPreviewViewport::SetSequence(int nSequence)
{
	m_nSequence = MAX(0, nSequence);
	m_flCycle = 0.0f;
	if (!m_bModelLoaded || !m_pEntity || m_pEntity->IsDynamicModelLoading())
		return;

	MDLCACHE_CRITICAL_SECTION();
	CStudioHdr* pHdr = m_pEntity->GetModelPtr();
	if (pHdr && pHdr->IsValid() && pHdr->SequencesAvailable())
	{
		int nMaxSeq = MAX(1, pHdr->GetNumSeq());
		m_nSequence = clamp(m_nSequence, 0, nMaxSeq - 1);
		m_pEntity->ResetSequence(m_nSequence);
		m_pEntity->SetCycle(0.0f);
	}
}

int CModelPreviewViewport::GetSequenceCount() const
{
	if (!m_bModelLoaded || !m_pEntity || m_pEntity->IsDynamicModelLoading())
		return 0;

	MDLCACHE_CRITICAL_SECTION();
	CStudioHdr* pHdr = m_pEntity->GetModelPtr();
	if (!pHdr || !pHdr->IsValid() || !pHdr->SequencesAvailable())
		return 0;
	return pHdr->GetNumSeq();
}

const char* CModelPreviewViewport::GetSequenceName(int nSeq) const
{
	if (!m_bModelLoaded || !m_pEntity || m_pEntity->IsDynamicModelLoading())
		return "";

	MDLCACHE_CRITICAL_SECTION();
	CStudioHdr* pHdr = m_pEntity->GetModelPtr();
	if (!pHdr || !pHdr->IsValid() || !pHdr->SequencesAvailable())
		return "";
	if (nSeq < 0 || nSeq >= pHdr->GetNumSeq())
		return "";
	return pHdr->pSeqdesc(nSeq).pszLabel();
}

int CModelPreviewViewport::GetBodyGroupCount() const
{
	if (!m_bModelLoaded || !m_pEntity || m_pEntity->IsDynamicModelLoading())
		return 0;

	MDLCACHE_CRITICAL_SECTION();
	CStudioHdr* pHdr = m_pEntity->GetModelPtr();
	if (!pHdr || !pHdr->IsValid())
		return 0;
	return m_pEntity->GetNumBodyGroups();
}

const char* CModelPreviewViewport::GetBodyGroupName(int iGroup) const
{
	if (!m_bModelLoaded || !m_pEntity || m_pEntity->IsDynamicModelLoading())
		return "";

	MDLCACHE_CRITICAL_SECTION();
	CStudioHdr* pHdr = m_pEntity->GetModelPtr();
	if (!pHdr || !pHdr->IsValid())
		return "";
	if (iGroup < 0 || iGroup >= m_pEntity->GetNumBodyGroups())
		return "";
	return m_pEntity->GetBodygroupName(iGroup);
}

int CModelPreviewViewport::GetBodyGroupValueCount(int iGroup) const
{
	if (!m_bModelLoaded || !m_pEntity || m_pEntity->IsDynamicModelLoading())
		return 0;

	MDLCACHE_CRITICAL_SECTION();
	CStudioHdr* pHdr = m_pEntity->GetModelPtr();
	if (!pHdr || !pHdr->IsValid())
		return 0;
	if (iGroup < 0 || iGroup >= m_pEntity->GetNumBodyGroups())
		return 0;
	return m_pEntity->GetBodygroupCount(iGroup);
}

int CModelPreviewViewport::GetBodyGroupValue(int iGroup) const
{
	if (!m_bModelLoaded || !m_pEntity || m_pEntity->IsDynamicModelLoading())
		return 0;

	MDLCACHE_CRITICAL_SECTION();
	CStudioHdr* pHdr = m_pEntity->GetModelPtr();
	if (!pHdr || !pHdr->IsValid())
		return 0;
	if (iGroup < 0 || iGroup >= m_pEntity->GetNumBodyGroups())
		return 0;
	return m_pEntity->GetBodygroup(iGroup);
}

void CModelPreviewViewport::SetBodyGroupValue(int iGroup, int nValue)
{
	if (!m_bModelLoaded || !m_pEntity || m_pEntity->IsDynamicModelLoading())
		return;

	MDLCACHE_CRITICAL_SECTION();
	CStudioHdr* pHdr = m_pEntity->GetModelPtr();
	if (!pHdr || !pHdr->IsValid())
		return;
	if (iGroup < 0 || iGroup >= m_pEntity->GetNumBodyGroups())
		return;
	m_pEntity->SetBodygroup(iGroup, nValue);
}

void CModelPreviewViewport::ApplyBodygroupList(const CUtlVector<BodygroupSetting_t>& vecBodygroups)
{
	if (m_bModelPending)
	{
		m_vecPendingBodygroups.RemoveAll();
		m_vecPendingBodygroups.AddVectorToTail(vecBodygroups);
		return;
	}

	if (!m_bModelLoaded || !m_pEntity || m_pEntity->IsDynamicModelLoading())
		return;

	MDLCACHE_CRITICAL_SECTION();
	CStudioHdr* pHdr = m_pEntity->GetModelPtr();
	if (!pHdr || !pHdr->IsValid())
		return;

	m_pEntity->m_nBody = 0;

	int nNumGroups = m_pEntity->GetNumBodyGroups();
	for (int i = 0; i < vecBodygroups.Count(); ++i)
	{
		const BodygroupSetting_t& bg = vecBodygroups[i];
		int iGroup = m_pEntity->FindBodygroupByName(bg.szName);
		if (iGroup < 0 && bg.szName[0] >= '0' && bg.szName[0] <= '9')
		{
			iGroup = atoi(bg.szName);
		}

		if (iGroup >= 0 && iGroup < nNumGroups)
		{
			m_pEntity->SetBodygroup(iGroup, bg.nValue);
		}
	}
}

//-----------------------------------------------------------------------------
// Mouse Controls
//-----------------------------------------------------------------------------
void CModelPreviewViewport::OnMousePressed(vgui::MouseCode code)
{
	vgui::input()->GetCursorPos(m_nLastCursorX, m_nLastCursorY);
	vgui::input()->SetMouseCapture(GetVPanel());

	if (code == MOUSE_LEFT)
	{
		m_bDraggingOrbit = true;
		m_bAutoRotate = false;
	}
	else if (code == MOUSE_RIGHT)
	{
		m_bDraggingZoom = true;
	}
	else if (code == MOUSE_MIDDLE)
	{
		m_bDraggingPan = true;
	}

	BaseClass::OnMousePressed(code);
}

void CModelPreviewViewport::OnMouseReleased(vgui::MouseCode code)
{
	if (code == MOUSE_LEFT)
		m_bDraggingOrbit = false;
	else if (code == MOUSE_RIGHT)
		m_bDraggingZoom = false;
	else if (code == MOUSE_MIDDLE)
		m_bDraggingPan = false;

	if (!m_bDraggingOrbit && !m_bDraggingZoom && !m_bDraggingPan)
	{
		vgui::input()->SetMouseCapture(NULL);
	}

	BaseClass::OnMouseReleased(code);
}

void CModelPreviewViewport::OnCursorMoved(int x, int y)
{
	int curX, curY;
	vgui::input()->GetCursorPos(curX, curY);
	int dx = curX - m_nLastCursorX;
	int dy = curY - m_nLastCursorY;
	m_nLastCursorX = curX;
	m_nLastCursorY = curY;

	if (m_bDraggingOrbit)
	{
		OrbitBy(-dx * 0.55f, dy * 0.45f);
	}
	if (m_bDraggingZoom)
	{
		ZoomBy(dy * 0.65f);
	}
	if (m_bDraggingPan)
	{
		PanVertical(dy * 0.25f);
	}

	BaseClass::OnCursorMoved(x, y);
}

void CModelPreviewViewport::OnMouseWheeled(int delta)
{
	ZoomBy(-delta * 8.0f);
}

//-----------------------------------------------------------------------------
// VGUI 2D Frame & 3D Studio Rendering
//-----------------------------------------------------------------------------
void CModelPreviewViewport::PaintBackground()
{
	int w, h;
	GetSize(w, h);

	// Deep charcoal/amber surface matching GamepadUI palette
	vgui::surface()->DrawSetColor(16, 11, 8, 255);
	vgui::surface()->DrawFilledRect(0, 0, w, h);

	// Subtle grid lines for spatial depth
	vgui::surface()->DrawSetColor(45, 29, 18, 120);
	const int step = 28;
	for (int gx = step; gx < w; gx += step)
	{
		vgui::surface()->DrawLine(gx, 0, gx, h);
	}
	for (int gy = step; gy < h; gy += step)
	{
		vgui::surface()->DrawLine(0, gy, w, gy);
	}

	// Orange hairline border
	vgui::surface()->DrawSetColor(255, 134, 44, 150);
	vgui::surface()->DrawOutlinedRect(0, 0, w, h);
}

void CModelPreviewViewport::Paint()
{
	BaseClass::Paint();

	double flNow = Plat_FloatTime();
	float flDt = clamp((float)(flNow - m_flLastPaintTime), 0.0f, 0.05f);
	m_flLastPaintTime = flNow;

	if (m_hInfoFont == vgui::INVALID_FONT)
	{
		m_hInfoFont = vgui::surface()->CreateFont();
		vgui::surface()->SetFontGlyphSet(m_hInfoFont, "Tahoma", 14, 500, 0, 0, vgui::ISurface::FONTFLAG_ANTIALIAS);
	}

	int w, h;
	GetSize(w, h);

	// Poll completion for dynamically streamed models / virtual animation headers
	if (m_bModelPending && m_pEntity)
	{
		MDLCACHE_CRITICAL_SECTION();
		if (!m_pEntity->IsDynamicModelLoading())
		{
			CStudioHdr* pPendingHdr = m_pEntity->GetModelPtr();
			if (pPendingHdr && pPendingHdr->IsValid() && pPendingHdr->SequencesAvailable())
			{
				FinalizeLoadedModel();
			}
		}
	}

	if (!m_bModelLoaded || !m_pEntity || m_pEntity->IsDynamicModelLoading() || !render || !studiorender || !modelrender || !materials)
	{
		if (m_szStatusText[0] && m_hInfoFont != vgui::INVALID_FONT && g_pVGuiLocalize)
		{
			wchar_t wszMsg[192];
			g_pVGuiLocalize->ConvertANSIToUnicode(m_szStatusText, wszMsg, sizeof(wszMsg));
			vgui::surface()->DrawSetTextFont(m_hInfoFont);
			vgui::surface()->DrawSetTextColor(227, 224, 224, 210);
			vgui::surface()->DrawSetTextPos(14, h / 2 - 8);
			vgui::surface()->DrawPrintText(wszMsg, wcslen(wszMsg));
		}
		return;
	}

	if (w <= 8 || h <= 8)
		return;

	MDLCACHE_CRITICAL_SECTION();
	CStudioHdr* pHdr = m_pEntity->GetModelPtr();
	if (!pHdr || !pHdr->IsValid() || !pHdr->SequencesAvailable())
		return;

	C_BaseAnimating::AutoAllowBoneAccess boneAccess(true, true);

	if (m_bAutoRotate && !m_bDraggingOrbit)
	{
		m_flYaw += flDt * 24.0f;
		if (m_flYaw >= 360.0f)
			m_flYaw -= 360.0f;
	}

	// Advance animation cycle safely even outside an active map
	if (pHdr->GetNumSeq() > 0 && m_nSequence >= 0 && m_nSequence < pHdr->GetNumSeq())
	{
		float flRate = m_pEntity->GetSequenceCycleRate(pHdr, m_nSequence);
		if (flRate > 0.0f)
		{
			m_flCycle += flDt * flRate;
			while (m_flCycle >= 1.0f)
				m_flCycle -= 1.0f;
			m_pEntity->SetCycle(m_flCycle);
		}
	}

	m_pEntity->InvalidateBoneCache();

	// Compute screen coordinates for 3D subrect
	int sx = 2;
	int sy = 2;
	LocalToScreen(sx, sy);

	// Compute orbit camera transform looking at (0, 0, m_flTargetZ)
	float flYawRad = DEG2RAD(m_flYaw);
	float flPitchRad = DEG2RAD(m_flPitch);
	float flCosPitch = cosf(flPitchRad);

	Vector vecTarget(0.0f, 0.0f, m_flTargetZ);
	Vector vecCamOffset(
		m_flDistance * flCosPitch * cosf(flYawRad),
		m_flDistance * flCosPitch * sinf(flYawRad),
		m_flDistance * sinf(flPitchRad));

	Vector vecCamOrigin = vecTarget + vecCamOffset;
	Vector vecForward = vecTarget - vecCamOrigin;
	VectorNormalize(vecForward);

	QAngle angCam;
	VectorAngles(vecForward, angCam);

	CViewSetup view;
	view.x = MAX(0, sx);
	view.y = MAX(0, sy);
	view.width = MAX(1, w - 4);
	view.height = MAX(1, h - 4);
	view.m_flAspectRatio = (float)view.width / (float)view.height;
	view.m_bOrtho = false;
	view.fov = 42.0f;
	view.origin = vecCamOrigin;
	view.angles = angCam;
	view.zNear = 4.0f;
	view.zFar = 2000.0f;

	// Flush pending 2D VGUI quads before switching render context into 3D view
	CMatRenderContextPtr pRenderContext(materials);
	pRenderContext->Flush();

	Frustum dummyFrustum;
	render->Push3DView(view, VIEW_CLEAR_DEPTH, NULL, dummyFrustum);

	pRenderContext->DepthRange(0.0f, 1.0f);
	pRenderContext->SetStencilEnable(false);

	float flWhite[3] = { 1.0f, 1.0f, 1.0f };
	render->SetColorModulation(flWhite);
	render->SetBlend(1.0f);
	studiorender->SetColorModulation(flWhite);
	studiorender->SetAlphaModulation(1.0f);
	modelrender->ForcedMaterialOverride(NULL);

	// Apply studio lighting suitable for both menu & in-game
	static Vector s_vecAmbient[6] =
	{
		Vector(0.45f, 0.45f, 0.48f),
		Vector(0.30f, 0.28f, 0.28f),
		Vector(0.38f, 0.36f, 0.34f),
		Vector(0.36f, 0.36f, 0.40f),
		Vector(0.56f, 0.54f, 0.50f),
		Vector(0.26f, 0.24f, 0.24f)
	};
	studiorender->SetAmbientLightColors(s_vecAmbient);

	LightDesc_t lights[2];
	lights[0].InitDirectional(Vector(-0.55f, -0.55f, -0.62f), Vector(1.25f, 1.15f, 1.05f));
	lights[1].InitDirectional(Vector(0.65f, 0.45f, 0.25f), Vector(0.55f, 0.62f, 0.72f));
	studiorender->SetLocalLights(2, lights);

	// Compute bones with advancing real time so idle/sequence animation evaluates on Main Menu
	m_pEntity->SetupBones(NULL, -1, BONE_USED_BY_ANYTHING, (float)flNow);
	m_pEntity->CreateModelInstance();

	modelrender->SuppressEngineLighting(true);
	m_pEntity->InternalDrawModel(STUDIO_RENDER);
	modelrender->SuppressEngineLighting(false);

	render->PopView(dummyFrustum);
	pRenderContext->Flush();

	// Overlay subtle viewport control hint
	if (m_hInfoFont != vgui::INVALID_FONT)
	{
		const wchar_t* pHint = L"LMB: Orbit   RMB / Wheel: Zoom   MMB: Height";
		vgui::surface()->DrawSetTextFont(m_hInfoFont);
		vgui::surface()->DrawSetTextColor(255, 134, 44, 180);
		vgui::surface()->DrawSetTextPos(10, h - 18);
		vgui::surface()->DrawPrintText(pHint, wcslen(pHint));
	}
}
