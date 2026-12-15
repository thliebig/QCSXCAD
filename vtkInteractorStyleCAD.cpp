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

#include <QKeyEvent>
#include <cmath>
#include <algorithm>

#include "vtkInteractorStyleCAD.h"

#include "vtkCamera.h"
#include "vtkCommand.h"
#include "vtkObjectFactory.h"
#include "vtkRenderer.h"
#include "vtkRenderWindow.h"
#include "vtkRenderWindowInteractor.h"

vtkStandardNewMacro(vtkInteractorStyleCAD);

namespace
{
const double kPi = 3.14159265358979323846;
const double kDegreesToRadians = kPi / 180.0;
const double kHalf = 0.5;

enum VecAxis { VecX = 0, VecY = 1, VecZ = 2 };
constexpr int kVecSize = VecZ + 1;

enum BoundsIndex { BoundsXMin = 0, BoundsXMax = 1, BoundsYMin = 2, BoundsYMax = 3, BoundsZMin = 4, BoundsZMax = 5 };
constexpr int kBoundsSize = BoundsZMax + 1;

enum SizeIndex { SizeWidth = 0, SizeHeight = 1 };
enum PixelIndex { PixelX = 0, PixelY = 1 };

// Navigation sensitivity, matched to vtkInteractorStyleTrackballCamera.
const double kOrbitDegreesPerPixel = 0.25;
const double kDollyPerPixel = 0.0032;
const double kWheelZoomStep = 1.2;
const double kZoomInFactor = 1.0 / kWheelZoomStep;
const double kZoomOutFactor = kWheelZoomStep;
// Arrow-key pan distance as a fraction of the viewport height.
const double kPanStepFraction = 0.05;
// Maximum pointer travel still treated as a middle-button click.
const double kClickThresholdPixels = 3.0;
const double kEpsilon = 1e-12;
const double kVectorEpsilon = 1e-30;
const double kNoZoom = 1.0;
const double kDefaultAspect = 1.0;
const double kDefaultSceneDiagonal = 1.0;
// Zoom limits relative to the visible scene diagonal.
const double kZoomRangeMin = 1e-6;
const double kZoomRangeMax = 1e6;
// Normalized viewport coordinates span [-1, 1].
const double kNormalizedSpan = 2.0;
const double kNormalizedOrigin = 1.0;

void VecCross(const double a[kVecSize], const double b[kVecSize], double out[kVecSize])
{
	out[VecX] = a[VecY]*b[VecZ] - a[VecZ]*b[VecY];
	out[VecY] = a[VecZ]*b[VecX] - a[VecX]*b[VecZ];
	out[VecZ] = a[VecX]*b[VecY] - a[VecY]*b[VecX];
}

double VecDot(const double a[kVecSize], const double b[kVecSize])
{
	return a[VecX]*b[VecX] + a[VecY]*b[VecY] + a[VecZ]*b[VecZ];
}

double VecNorm(const double v[kVecSize])
{
	return std::sqrt(VecDot(v,v));
}

bool VecNormalize(double v[kVecSize])
{
	double n = VecNorm(v);
	if (!(n > kVectorEpsilon))
		return false;
	v[VecX] /= n; v[VecY] /= n; v[VecZ] /= n;
	return true;
}

void VecRotate(const double v[kVecSize], const double axis[kVecSize], double angleRad, double out[kVecSize])
{
	double c = std::cos(angleRad), s = std::sin(angleRad);
	double cross[kVecSize];
	VecCross(axis, v, cross);
	double d = VecDot(axis, v) * (1.0 - c);
	out[VecX] = v[VecX]*c + cross[VecX]*s + axis[VecX]*d;
	out[VecY] = v[VecY]*c + cross[VecY]*s + axis[VecY]*d;
	out[VecZ] = v[VecZ]*c + cross[VecZ]*s + axis[VecZ]*d;
}

bool GetCameraBasis(vtkCamera *camera, double right[kVecSize], double up[kVecSize], double &distance)
{
	double position[kVecSize], focalPoint[kVecSize], direction[kVecSize];
	camera->GetPosition(position);
	camera->GetFocalPoint(focalPoint);
	camera->GetViewUp(up);
	for (int i=0;i<kVecSize;++i)
		direction[i] = focalPoint[i] - position[i];
	distance = VecNorm(direction);
	if (!VecNormalize(direction))
		return false;
	VecCross(direction, up, right);
	if (!VecNormalize(right))
		return false;
	VecCross(right, direction, up);
	return VecNormalize(up);
}

bool GetRendererSize(vtkRenderer *renderer, int &width, int &height)
{
	int *size = renderer->GetSize();
	width = size[SizeWidth];
	height = size[SizeHeight];
	if (width <= 0 || height <= 0)
	{
		vtkRenderWindow *window = renderer->GetRenderWindow();
		if (!window)
			return false;
		int *wsize = window->GetSize();
		width = wsize[SizeWidth];
		height = wsize[SizeHeight];
	}
	return width > 0 && height > 0;
}

}

vtkInteractorStyleCAD::vtkInteractorStyleCAD()
{
	m_Renderer = NULL;
	m_MouseMode = MouseMode::None;
	m_ButtonsDown = Button::None;
	m_MouseMoved = false;
}

vtkInteractorStyleCAD::~vtkInteractorStyleCAD()
{
}

void vtkInteractorStyleCAD::RenderIf(bool render)
{
	if (render && m_Renderer && m_Renderer->GetRenderWindow())
		m_Renderer->GetRenderWindow()->GetInteractor()->Render();
}

void vtkInteractorStyleCAD::RefreshClipping()
{
	m_Renderer->ResetCameraClippingRange();
}

double vtkInteractorStyleCAD::SceneDiagonal(const double *position, const double *focalPoint) const
{
	double bounds[kBoundsSize];
	m_Renderer->ComputeVisiblePropBounds(bounds);
	double diagonal = 0.0;
	if (bounds[BoundsXMin] <= bounds[BoundsXMax] && bounds[BoundsYMin] <= bounds[BoundsYMax] && bounds[BoundsZMin] <= bounds[BoundsZMax])
	{
		double dx = bounds[BoundsXMax] - bounds[BoundsXMin];
		double dy = bounds[BoundsYMax] - bounds[BoundsYMin];
		double dz = bounds[BoundsZMax] - bounds[BoundsZMin];
		diagonal = std::sqrt(dx*dx + dy*dy + dz*dz);
	}
	if (!std::isfinite(diagonal) || diagonal <= kEpsilon)
	{
		double d[kVecSize] = { focalPoint[VecX]-position[VecX], focalPoint[VecY]-position[VecY], focalPoint[VecZ]-position[VecZ] };
		diagonal = VecNorm(d);
	}
	if (!std::isfinite(diagonal) || diagonal <= kEpsilon)
		diagonal = kDefaultSceneDiagonal;
	return diagonal;
}

double vtkInteractorStyleCAD::ZoomFactor(double factor) const
{
	if (!std::isfinite(factor) || factor <= 0.0)
		return kNoZoom;
	vtkCamera *camera = m_Renderer->GetActiveCamera();
	double position[kVecSize], focalPoint[kVecSize];
	camera->GetPosition(position);
	camera->GetFocalPoint(focalPoint);
	double diagonal = SceneDiagonal(position, focalPoint);
	double minimum = diagonal * kZoomRangeMin;
	double maximum = diagonal * kZoomRangeMax;

	if (camera->GetParallelProjection())
	{
		double scale = camera->GetParallelScale();
		if (!(scale > 0.0))
			return kNoZoom;
		return std::min(std::max(scale * factor, minimum), maximum) / scale;
	}

	double d[kVecSize] = { focalPoint[VecX]-position[VecX], focalPoint[VecY]-position[VecY], focalPoint[VecZ]-position[VecZ] };
	double distance = VecNorm(d);
	if (!(distance > 0.0))
		return kNoZoom;
	return std::min(std::max(distance * factor, minimum), maximum) / distance;
}

void vtkInteractorStyleCAD::ZoomAtPixel(double x, double y, double factor)
{
	vtkCamera *camera = m_Renderer->GetActiveCamera();
	double applied = ZoomFactor(factor);
	if (!(applied > 0.0) || std::fabs(applied - kNoZoom) < kEpsilon)
		return;

	int width, height;
	if (!GetRendererSize(m_Renderer, width, height))
		return;

	double right[kVecSize], up[kVecSize], distance;
	if (!GetCameraBasis(camera, right, up, distance))
		return;

	double position[kVecSize], focalPoint[kVecSize];
	camera->GetPosition(position);
	camera->GetFocalPoint(focalPoint);

	bool parallel = camera->GetParallelProjection() != 0;
	double scale = camera->GetParallelScale();
	double halfHeight = parallel ? scale : distance * std::tan(camera->GetViewAngle() * kDegreesToRadians * kHalf);
	if (!(halfHeight > 0.0))
		return;
	double halfWidth = halfHeight * (double)width / (double)height;

	double nx = kNormalizedSpan * x / (double)width - kNormalizedOrigin;
	double ny = kNormalizedSpan * y / (double)height - kNormalizedOrigin;
	double anchor[kVecSize];
	for (int i=0;i<kVecSize;++i)
		anchor[i] = focalPoint[i] + right[i]*nx*halfWidth + up[i]*ny*halfHeight;

	double newPosition[kVecSize], newFocalPoint[kVecSize];
	for (int i=0;i<kVecSize;++i)
	{
		newPosition[i] = anchor[i] + (position[i] - anchor[i]) * applied;
		newFocalPoint[i] = anchor[i] + (focalPoint[i] - anchor[i]) * applied;
	}
	if (parallel)
		for (int i=0;i<kVecSize;++i)
			newPosition[i] = newFocalPoint[i] + position[i] - focalPoint[i];
	camera->SetPosition(newPosition);
	camera->SetFocalPoint(newFocalPoint);
	if (parallel)
		camera->SetParallelScale(scale * applied);
	RefreshClipping();
	RenderIf(true);
}

void vtkInteractorStyleCAD::PanPixels(double dxRight, double dyUp)
{
	if (dxRight == 0.0 && dyUp == 0.0)
		return;
	vtkCamera *camera = m_Renderer->GetActiveCamera();
	int width, height;
	if (!GetRendererSize(m_Renderer, width, height))
		return;

	double right[kVecSize], up[kVecSize], distance;
	if (!GetCameraBasis(camera, right, up, distance))
		return;
	double halfHeight = camera->GetParallelProjection()
		? camera->GetParallelScale()
		: distance * std::tan(camera->GetViewAngle() * kDegreesToRadians * kHalf);
	if (!(halfHeight > 0.0))
		return;
	double worldPerPixel = kNormalizedSpan * halfHeight / (double)height;

	double position[kVecSize], focalPoint[kVecSize];
	camera->GetPosition(position);
	camera->GetFocalPoint(focalPoint);
	for (int i=0;i<kVecSize;++i)
	{
		double delta = (right[i]*dxRight + up[i]*dyUp) * worldPerPixel;
		position[i] -= delta;
		focalPoint[i] -= delta;
	}
	camera->SetPosition(position);
	camera->SetFocalPoint(focalPoint);
	RefreshClipping();
	RenderIf(true);
}

void vtkInteractorStyleCAD::RecenterAtPixel(double x, double y)
{
	vtkCamera *camera = m_Renderer->GetActiveCamera();
	int width, height;
	if (!GetRendererSize(m_Renderer, width, height))
		return;
	double right[kVecSize], up[kVecSize], distance;
	if (!GetCameraBasis(camera, right, up, distance))
		return;

	double position[kVecSize], focalPoint[kVecSize];
	camera->GetPosition(position);
	camera->GetFocalPoint(focalPoint);
	bool parallel = camera->GetParallelProjection() != 0;
	double halfHeight = parallel
		? camera->GetParallelScale()
		: distance * std::tan(camera->GetViewAngle() * kDegreesToRadians * kHalf);
	double halfWidth = halfHeight * (double)width / (double)height;
	double nx = kNormalizedSpan * x / (double)width - kNormalizedOrigin;
	double ny = kNormalizedSpan * y / (double)height - kNormalizedOrigin;
	double anchor[kVecSize];
	for (int i=0;i<kVecSize;++i)
		anchor[i] = focalPoint[i] + right[i]*nx*halfWidth + up[i]*ny*halfHeight;

	for (int i=0;i<kVecSize;++i)
	{
		position[i] += anchor[i] - focalPoint[i];
		focalPoint[i] = anchor[i];
	}
	camera->SetPosition(position);
	camera->SetFocalPoint(focalPoint);
	RefreshClipping();
	RenderIf(true);
}

void vtkInteractorStyleCAD::OrbitPixels(double dx, double dyScreen)
{
	if (dx == 0.0 && dyScreen == 0.0)
		return;
	vtkCamera *camera = m_Renderer->GetActiveCamera();
	double right[kVecSize], up[kVecSize], distance;
	if (!GetCameraBasis(camera, right, up, distance))
		return;

	double position[kVecSize], focalPoint[kVecSize], originalUp[kVecSize];
	camera->GetPosition(position);
	camera->GetFocalPoint(focalPoint);
	camera->GetViewUp(originalUp);
	VecNormalize(originalUp);
	double offset[kVecSize] = { position[VecX]-focalPoint[VecX], position[VecY]-focalPoint[VecY], position[VecZ]-focalPoint[VecZ] };
	int width, height;
	double aspect = (GetRendererSize(m_Renderer, width, height) && height > 0)
		? (double)width / (double)height : kDefaultAspect;
	double anglePerPixel = kOrbitDegreesPerPixel * kDegreesToRadians;
	double pitch = -dyScreen * anglePerPixel * aspect;
	double yaw = -dx * anglePerPixel;
	double a[kVecSize], b[kVecSize];

	VecRotate(offset, right, pitch, a);
	VecRotate(a, originalUp, yaw, b);
	for (int i=0;i<kVecSize;++i)
		offset[i] = b[i];
	VecRotate(originalUp, right, pitch, a);
	VecRotate(a, originalUp, yaw, b);

	camera->SetPosition(focalPoint[VecX]+offset[VecX], focalPoint[VecY]+offset[VecY], focalPoint[VecZ]+offset[VecZ]);
	camera->SetViewUp(b);
	camera->OrthogonalizeViewUp();
	RefreshClipping();
	RenderIf(true);
}

bool vtkInteractorStyleCAD::HandleKeyEvent(QKeyEvent *event)
{
	if (!m_Renderer || !event)
		return false;
	int key = event->key();
	if (key != Qt::Key_Left && key != Qt::Key_Right && key != Qt::Key_Up && key != Qt::Key_Down)
		return false;
	if ((event->modifiers() & ~Qt::KeypadModifier) != Qt::NoModifier)
		return false;
	int width, height;
	if (!GetRendererSize(m_Renderer, width, height))
		return true;
	double step = kPanStepFraction * height;
	if (key == Qt::Key_Left)
		PanPixels(-step, 0.0);
	else if (key == Qt::Key_Right)
		PanPixels(step, 0.0);
	else if (key == Qt::Key_Up)
		PanPixels(0.0, step);
	else
		PanPixels(0.0, -step);
	return true;
}

void vtkInteractorStyleCAD::ButtonDown(Button button)
{
	vtkRenderWindowInteractor *iren = this->GetInteractor();
	if (!iren || !m_Renderer || (m_ButtonsDown & button) != Button::None)
		return;

	int pos[PixelSize];
	iren->GetEventPosition(pos);
	bool first = (m_ButtonsDown == Button::None);
	if (first)
	{
		m_PressPos[PixelX] = pos[PixelX];
		m_PressPos[PixelY] = pos[PixelY];
		m_MouseMoved = false;
		m_MouseMode = MouseMode::None;
	}
	m_ButtonsDown |= button;

	if (button == Button::Middle)
	{
		if (first)
			m_MouseMode = MouseMode::PendingMiddle;
	}
	else if (button == Button::Left)
	{
		// FreeCAD chord (middle, then left) and the existing left-drag alias.
		m_MouseMode = (first && iren->GetShiftKey()) ? MouseMode::Pan : MouseMode::Orbit;
		if (!first)
			m_MouseMoved = true;
	}
	else if (button == Button::Right)
	{
		if ((m_ButtonsDown & Button::Middle) != Button::None)
			m_MouseMode = MouseMode::Orbit; // FreeCAD's alternate orbit chord
		else
		{
			bool ctrl = iren->GetControlKey() != 0;
			bool shift = iren->GetShiftKey() != 0;
			if (ctrl && shift)
				m_MouseMode = MouseMode::Dolly;
			else if (shift)
				m_MouseMode = MouseMode::Orbit;
			else if (ctrl)
				m_MouseMode = MouseMode::Pan;
			else
				m_MouseMode = MouseMode::Dolly; // existing right-drag zoom
		}
		m_MouseMoved = true;
	}
	if (first)
		this->InvokeEvent(vtkCommand::StartInteractionEvent);
}

void vtkInteractorStyleCAD::ButtonUp(Button button)
{
	vtkRenderWindowInteractor *iren = this->GetInteractor();
	if (!iren || (m_ButtonsDown & button) == Button::None)
		return;

	bool clickRecenter = (button == Button::Middle && m_MouseMode == MouseMode::PendingMiddle
	                      && !m_MouseMoved && m_ButtonsDown == button);
	m_ButtonsDown &= ~button;

	if (clickRecenter)
		RecenterAtPixel(m_PressPos[PixelX], m_PressPos[PixelY]);

	if (m_ButtonsDown == Button::None)
	{
		m_MouseMode = MouseMode::None;
		m_MouseMoved = false;
		this->InvokeEvent(vtkCommand::EndInteractionEvent);
	}
	else if (m_MouseMode == MouseMode::Orbit)
	{
		// Middle alone pans again; any other remaining button keeps orbiting.
		if (m_ButtonsDown == Button::Middle)
			m_MouseMode = MouseMode::Pan;
		m_MouseMoved = true;
	}
	else
	{
		m_MouseMode = MouseMode::None;
		m_MouseMoved = true;
	}
}

void vtkInteractorStyleCAD::OnMouseMove()
{
	vtkRenderWindowInteractor *iren = this->GetInteractor();
	if (!iren || m_ButtonsDown == Button::None)
		return;
	int pos[PixelSize], last[PixelSize], dx, dy;
	iren->GetEventPosition(pos);
	iren->GetLastEventPosition(last);

	if (!m_MouseMoved)
	{
		double ddx = pos[PixelX] - m_PressPos[PixelX];
		double ddy = pos[PixelY] - m_PressPos[PixelY];
		if (std::sqrt(ddx*ddx + ddy*ddy) <= kClickThresholdPixels)
			return;
		m_MouseMoved = true;
		if (m_MouseMode == MouseMode::PendingMiddle)
			m_MouseMode = MouseMode::Pan;
		dx = pos[PixelX] - m_PressPos[PixelX];
		dy = pos[PixelY] - m_PressPos[PixelY];
	}
	else
	{
		dx = pos[PixelX] - last[PixelX];
		dy = pos[PixelY] - last[PixelY];
	}

	// VTK interactor coordinates have their origin at the bottom-left, so a
	// positive dy is an upward mouse motion. Keep the original trackball
	// directions (e.g. middle-drag down moves the camera down).
	switch (m_MouseMode)
	{
	case MouseMode::Pan:
		PanPixels(dx, dy);
		break;
	case MouseMode::Orbit:
		OrbitPixels(dx, -dy);
		break;
	case MouseMode::Dolly:
		if (dy != 0)
			ZoomAtPixel(pos[PixelX], pos[PixelY], std::exp(-dy * kDollyPerPixel));
		break;
	default:
		break;
	}
	this->InvokeEvent(vtkCommand::InteractionEvent);
}

void vtkInteractorStyleCAD::OnLeftButtonDown() { ButtonDown(Button::Left); }
void vtkInteractorStyleCAD::OnLeftButtonUp() { ButtonUp(Button::Left); }
void vtkInteractorStyleCAD::OnMiddleButtonDown() { ButtonDown(Button::Middle); }
void vtkInteractorStyleCAD::OnMiddleButtonUp() { ButtonUp(Button::Middle); }
void vtkInteractorStyleCAD::OnRightButtonDown() { ButtonDown(Button::Right); }
void vtkInteractorStyleCAD::OnRightButtonUp() { ButtonUp(Button::Right); }
#if VTK_MAJOR_VERSION>9 || (VTK_MAJOR_VERSION==9 && VTK_MINOR_VERSION>=1)
void vtkInteractorStyleCAD::OnLeftButtonDoubleClick() { ButtonDown(Button::Left); }
void vtkInteractorStyleCAD::OnMiddleButtonDoubleClick() { ButtonDown(Button::Middle); }
void vtkInteractorStyleCAD::OnRightButtonDoubleClick() { ButtonDown(Button::Right); }
#endif

void vtkInteractorStyleCAD::OnMouseWheelForward()
{
	vtkRenderWindowInteractor *iren = this->GetInteractor();
	if (!iren)
		return;
	int pos[PixelSize];
	iren->GetEventPosition(pos);
	ZoomAtPixel(pos[PixelX], pos[PixelY], kZoomInFactor);
}

void vtkInteractorStyleCAD::OnMouseWheelBackward()
{
	vtkRenderWindowInteractor *iren = this->GetInteractor();
	if (!iren)
		return;
	int pos[PixelSize];
	iren->GetEventPosition(pos);
	ZoomAtPixel(pos[PixelX], pos[PixelY], kZoomOutFactor);
}
