/*
*	Copyright (C) 2026 QCSXCAD contributors
*
*	This program is free software: you can redistribute it and/or modify
*	it under the terms of the GNU Lesser General Public License as published
*	by the Free Software Foundation, either version 3 of the License, or
*	(at your option) any later version.
*
*	This program is distributed in the hope that it will be useful,
*	but WITHOUT ANY WARRANTY; without even the implied warranty of
*	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
*	GNU Lesser General Public License for more details.
*
*	You should have received a copy of the GNU Lesser General Public License
*	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef _VTKINTERACTORSTYLECAD_H_
#define _VTKINTERACTORSTYLECAD_H_

#include "vtkInteractorStyleTrackballCamera.h"
#include "vtkVersion.h"

class QKeyEvent;
class vtkRenderer;

class vtkInteractorStyleCAD : public vtkInteractorStyleTrackballCamera
{
public:
	static vtkInteractorStyleCAD *New();
	vtkTypeMacro(vtkInteractorStyleCAD, vtkInteractorStyleTrackballCamera);

	void SetRenderer(vtkRenderer *renderer) { m_Renderer = renderer; }

	void OnMouseMove() override;
	void OnLeftButtonDown() override;
	void OnLeftButtonUp() override;
	void OnMiddleButtonDown() override;
	void OnMiddleButtonUp() override;
	void OnRightButtonDown() override;
	void OnRightButtonUp() override;
#if VTK_MAJOR_VERSION>9 || (VTK_MAJOR_VERSION==9 && VTK_MINOR_VERSION>=1)
	void OnLeftButtonDoubleClick() override;
	void OnMiddleButtonDoubleClick() override;
	void OnRightButtonDoubleClick() override;
#endif
	void OnMouseWheelForward() override;
	void OnMouseWheelBackward() override;

	//! Pan with the arrow keys.
	bool HandleKeyEvent(QKeyEvent *event);

protected:
	vtkInteractorStyleCAD();
	~vtkInteractorStyleCAD() override;

	enum class Button : unsigned
	{
		None   = 0,
		Left   = 1u << 0,
		Right  = 1u << 1,
		Middle = 1u << 2
	};
	friend constexpr Button operator|(Button a, Button b)
	{
		return static_cast<Button>(static_cast<unsigned>(a) | static_cast<unsigned>(b));
	}
	friend constexpr Button operator&(Button a, Button b)
	{
		return static_cast<Button>(static_cast<unsigned>(a) & static_cast<unsigned>(b));
	}
	friend constexpr Button operator~(Button a)
	{
		return static_cast<Button>(~static_cast<unsigned>(a));
	}
	friend Button& operator|=(Button &a, Button b) { return a = a | b; }
	friend Button& operator&=(Button &a, Button b) { return a = a & b; }

	static constexpr int PixelSize = 2;

	void ButtonDown(Button button);
	void ButtonUp(Button button);
	void RenderIf(bool render);
	void RefreshClipping();
	void PanPixels(double dxRight, double dyUp);
	void ZoomAtPixel(double x, double y, double factor);
	void RecenterAtPixel(double x, double y);
	void OrbitPixels(double dx, double dyScreen);
	double SceneDiagonal(const double *position, const double *focalPoint) const;
	double ZoomFactor(double factor) const;

	vtkRenderer *m_Renderer;

	enum class MouseMode { None, PendingMiddle, Pan, Orbit, Dolly };
	MouseMode m_MouseMode;
	Button m_ButtonsDown;
	int m_PressPos[PixelSize];
	bool m_MouseMoved;
};

#endif //_VTKINTERACTORSTYLECAD_H_
