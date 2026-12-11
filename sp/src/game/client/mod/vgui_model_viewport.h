//========= Copyright Mod Team, All rights reserved. ==========================//
//
// Purpose: Interactive 3D .mdl preview viewport rendered inside VGUI using
//          menu-model C_BaseAnimating + IVRenderView::Push3DView / PopView.
//
//=============================================================================//

#ifndef VGUI_MODEL_VIEWPORT_H
#define VGUI_MODEL_VIEWPORT_H
#ifdef _WIN32
#pragma once
#endif

#include <vgui_controls/EditablePanel.h>
#include "utlvector.h"
#include "npc_modelpack_shared.h"

class C_PreviewModelEntity;

//-----------------------------------------------------------------------------
// Interactive 3D Model Viewport Control (Orbit, Zoom, Pan, Seq, Skin, BG)
//-----------------------------------------------------------------------------
class CModelPreviewViewport : public vgui::EditablePanel
{
	DECLARE_CLASS_SIMPLE( CModelPreviewViewport, vgui::EditablePanel );

public:
	CModelPreviewViewport( vgui::Panel *pParent, const char *pName );
	virtual ~CModelPreviewViewport();

	// Load and configure preview model
	bool SetModelPath( const char *pszModelPath );
	const char *GetModelPath() const { return m_szModelPath; }
	bool HasValidModel() const { return m_bModelLoaded; }

	void SetSkin( int nSkin );
	int GetSkin() const { return m_nSkin; }
	int GetSkinCount() const;

	void SetSequence( int nSequence );
	int GetSequence() const { return m_nSequence; }
	int GetSequenceCount() const;
	const char *GetSequenceName( int nSeq ) const;

	int GetBodyGroupCount() const;
	const char *GetBodyGroupName( int iGroup ) const;
	int GetBodyGroupValueCount( int iGroup ) const;
	int GetBodyGroupValue( int iGroup ) const;
	void SetBodyGroupValue( int iGroup, int nValue );
	void ApplyBodygroupList( const CUtlVector<BodygroupSetting_t> &vecBodygroups );

	void SetAutoRotate( bool bAutoRotate ) { m_bAutoRotate = bAutoRotate; }
	bool IsAutoRotate() const { return m_bAutoRotate; }

	void ResetCamera();
	void ZoomBy( float flDelta );
	void OrbitBy( float flDeltaYaw, float flDeltaPitch );
	void PanVertical( float flDeltaZ );

protected:
	virtual void PaintBackground();
	virtual void Paint();
	virtual void OnMousePressed( vgui::MouseCode code );
	virtual void OnMouseReleased( vgui::MouseCode code );
	virtual void OnCursorMoved( int x, int y );
	virtual void OnMouseWheeled( int delta );

private:
	void DestroyPreviewEntity();
	void FinalizeLoadedModel();
	void FrameCameraToModel();

	C_PreviewModelEntity *m_pEntity;
	char m_szModelPath[MODELPACK_MAX_PATH];
	char m_szStatusText[128];
	bool m_bModelLoaded;
	bool m_bModelPending;
	CUtlVector<BodygroupSetting_t> m_vecPendingBodygroups;

	int m_nSkin;
	int m_nSequence;
	float m_flCycle;
	double m_flLastPaintTime;

	// Camera orbit state
	float m_flYaw;
	float m_flPitch;
	float m_flDistance;
	float m_flTargetZ;
	float m_flDefaultDistance;
	float m_flDefaultTargetZ;
	bool m_bAutoRotate;

	// Mouse drag tracking
	bool m_bDraggingOrbit;
	bool m_bDraggingZoom;
	bool m_bDraggingPan;
	int m_nLastCursorX;
	int m_nLastCursorY;

	vgui::HFont m_hInfoFont;
};

#endif // VGUI_MODEL_VIEWPORT_H
