/*
*	Copyright (C) 2005,2006,2007,2008,2009,2010 Thorsten Liebig (Thorsten.Liebig@gmx.de)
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

// Must be the first include file on MSVC
#ifndef  __GNUC__
#define _USE_MATH_DEFINES
#include <cmath>
#else
#include <cmath>
#endif

#include <iostream>

#include "VTKPrimitives.h"
#include "vtkRenderer.h"
#include "vtkActorCollection.h"

#include "vtkPolyDataMapper.h"
#include "vtkLODActor.h"
#include "vtkActor.h"
#include "vtkProperty.h"
#include "vtkArrowSource.h"
#include "vtkVectorText.h"
#include "vtkFollower.h"
#include "vtkTriangleFilter.h"
#include "vtkTransform.h"
#include "vtkTransformFilter.h"
#include "vtkAppendPolyData.h"
#include "vtkXMLPolyDataWriter.h"
#include "vtkSTLWriter.h"
#include "vtkPLYWriter.h"

VTKPrimitives::VTKPrimitives(vtkRenderer *Renderer)
{
	ren = Renderer;

	ActorColl = vtkActorCollection::New();

	m_PolyDataCollection = vtkAppendPolyData::New();
}

VTKPrimitives::~VTKPrimitives()
{
	ActorColl->InitTraversal();
	vtkActor* act=NULL;
	while ((act=ActorColl->GetNextActor()))
	{
		ren->RemoveActor(act);
		act->Delete();
	}
	ActorColl->Delete();
	ActorColl=NULL;

	if (m_PolyDataCollection)
		m_PolyDataCollection->Delete();
	m_PolyDataCollection=NULL;
}

VTKPrimitives::VTKPrimitives()
{
}

void VTKPrimitives::AddArrow(double *dStart, double *dEnd, double *dRGB, double dOpacity, int iResolution, const double* tf_matrix)
{
	double alpha=0,beta=0;
	double dvector[3]={dEnd[0]-dStart[0],dEnd[1]-dStart[1],dEnd[2]-dStart[2]};
	double length=sqrt( dvector[0]*dvector[0]+dvector[1]*dvector[1]+dvector[2]*dvector[2] ) ;
	if (length==0) { fprintf(stderr," Error Arrow Length ist Zero.. Abort..."); exit(1); } 
	vtkArrowSource *Source = vtkArrowSource::New();
	vtkTransform *transform = vtkTransform::New();
	vtkTransformFilter *transformFilter = vtkTransformFilter::New();
	Source->SetTipResolution(iResolution);
	Source->SetShaftResolution(iResolution);
	Source->SetTipLength(0.15);
	Source->SetTipRadius(0.03);
	Source->SetShaftRadius(0.01);

	alpha=VectorAngel(dvector[0],sqrt(dvector[1]*dvector[1]+dvector[2]*dvector[2]),0,0,1,0);
	beta=VectorAngel(0,dvector[1],dvector[2],0,1,0);
	if (dvector[0]>0) alpha=-alpha;
	if (dvector[2]<0) beta=-beta;
	transform->RotateWXYZ(beta,1,0,0);
	transform->RotateWXYZ(alpha,0,0,1);
	transform->RotateWXYZ(90,0,0,1);

	transform->PostMultiply();

#if VTK_MAJOR_VERSION>=6
	transformFilter->SetInputConnection(Source->GetOutputPort());
#else
	transformFilter->SetInput(Source->GetOutput());
#endif
	transformFilter->SetTransform(transform);

	AddPolyData(transformFilter->GetOutputPort(), dRGB, dOpacity, tf_matrix);

	Source->Delete();
	transform->Delete();
	transformFilter->Delete();
}

void VTKPrimitives::AddLabel(char *cText, double *dCoords, double *dRGB, double dOpacity, double dscale, const double* tf_matrix)
{
	vtkVectorText *text = vtkVectorText::New();
	vtkPolyDataMapper *Mapper = vtkPolyDataMapper::New();
	vtkFollower *Actor = vtkFollower::New();
	text->SetText(cText);

	vtkTransformFilter* filter = vtkTransformFilter::New();
	vtkTransform* vtrans = vtkTransform::New();
#if VTK_MAJOR_VERSION>=6
	filter->SetInputConnection(text->GetOutputPort());
#else
	filter->SetInput(text->GetOutput());
#endif

	if (tf_matrix)
		vtrans->SetMatrix(tf_matrix);
	filter->SetTransform(vtrans);

	m_PolyDataCollection->AddInputConnection(filter->GetOutputPort());
	Mapper->SetInputConnection(filter->GetOutputPort());
	Actor->SetMapper(Mapper);
	Actor->SetScale(dscale);
	Actor->SetCamera(ren->GetActiveCamera());
	Actor->GetProperty()->SetColor(dRGB);
	Actor->GetProperty()->SetOpacity(dOpacity);
	Actor->SetPosition(dCoords);

	ren->AddActor(Actor);
	ActorColl->AddItem(Actor);

	Mapper->Delete();
	text->Delete();
	filter->Delete();
	vtrans->Delete();
}

vtkActor* VTKPrimitives::AddPolyData(vtkPolyData* polydata, double *dRGB, double dOpacity, const double* tf_matrix)
{
	vtkTransformFilter* filter = vtkTransformFilter::New();
	vtkTransform* vtrans = vtkTransform::New();
#if VTK_MAJOR_VERSION>=6
	filter->SetInputData(polydata);
#else
	filter->SetInput(polydata);
#endif
	if (tf_matrix)
		vtrans->SetMatrix(tf_matrix);
	filter->SetTransform(vtrans);

#if VTK_MAJOR_VERSION>=6
	m_PolyDataCollection->AddInputConnection(filter->GetOutputPort());
#else
	m_PolyDataCollection->AddInput(filter->GetPolyDataOutput());
#endif

	vtkPolyDataMapper *Mapper = vtkPolyDataMapper::New();
	Mapper->SetInputConnection(filter->GetOutputPort());
	Mapper->ScalarVisibilityOff();
// vtkLODActor builds its two lower levels of detail with
// vtkPolyDataMapper::ShallowCopy(), which on VTK 9.0 and 9.1 copies the shader
// code through the mapper's own deprecated setters. Every actor then prints six
// deprecation warnings about VTK's own code and buries the output of a run.
// Fixed in VTK 9.2, and VTK 8 and older never deprecated those setters. The
// levels of detail only matter while interactively moving a very large
// structure, so fall back to a plain vtkActor in between.
#if (VTK_MAJOR_VERSION==9 && VTK_MINOR_VERSION<2)
	vtkActor *Actor = vtkActor::New();
#else
	vtkActor *Actor = vtkLODActor::New();
#endif
	Actor->SetMapper(Mapper);
	Actor->GetProperty()->RemoveAllTextures();
	Actor->GetProperty()->SetColor(dRGB);
	Actor->GetProperty()->SetOpacity(dOpacity);

	ActorColl->AddItem(Actor);
	ren->AddActor(Actor);

	filter->Delete();
	vtrans->Delete();
	Mapper->Delete();

	return Actor;
}

vtkActor* VTKPrimitives::AddPolyData(vtkAlgorithmOutput* polydata_port, double *dRGB, double dOpacity, const double* tf_matrix)
{
	vtkTransformFilter* filter = vtkTransformFilter::New();
	vtkTransform* vtrans = vtkTransform::New();
	filter->SetInputConnection(polydata_port);
	if (tf_matrix)
		vtrans->SetMatrix(tf_matrix);
	filter->SetTransform(vtrans);

#if VTK_MAJOR_VERSION>=6
	m_PolyDataCollection->AddInputConnection(filter->GetOutputPort());
#else
	m_PolyDataCollection->AddInput(filter->GetPolyDataOutput());
#endif

	vtkPolyDataMapper *Mapper = vtkPolyDataMapper::New();
	Mapper->SetInputConnection(filter->GetOutputPort());
	Mapper->ScalarVisibilityOff();
// no vtkLODActor on VTK 9.0/9.1, see above
#if (VTK_MAJOR_VERSION==9 && VTK_MINOR_VERSION<2)
	vtkActor *Actor = vtkActor::New();
#else
	vtkActor *Actor = vtkLODActor::New();
#endif
	Actor->SetMapper(Mapper);
	Actor->GetProperty()->RemoveAllTextures();
	Actor->GetProperty()->SetColor(dRGB);
	Actor->GetProperty()->SetOpacity(dOpacity);

	ActorColl->AddItem(Actor);
	ren->AddActor(Actor);

	filter->Delete();
	vtrans->Delete();
	Mapper->Delete();

	return Actor;
}

void VTKPrimitives::SetOpacity2All(double opacity)
{
	ActorColl->InitTraversal();
	vtkActor* act=NULL;
	while ((act=ActorColl->GetNextActor()))
	{
		act->GetProperty()->SetOpacity(opacity);
	}
}

void VTKPrimitives::WritePolyData2File(const char* filename, double scale)
{
	std::cout << "VTKPrimitives::WritePolyData2File: Dump to vtk file: " << filename << " -- Using scale: " << scale << std::endl;
	vtkXMLPolyDataWriter* writer  = vtkXMLPolyDataWriter::New();
	writer->SetFileName(filename);

	if (scale==1.0)
	{
#if VTK_MAJOR_VERSION>=6
		writer->SetInputConnection(m_PolyDataCollection->GetOutputPort());
#else
		writer->SetInput(m_PolyDataCollection->GetOutput());
#endif
		writer->Write();
	}
	else
	{
		vtkTransform *transform = vtkTransform::New();
		vtkTransformFilter *transformFilter = vtkTransformFilter::New();

#if VTK_MAJOR_VERSION>=6
		transformFilter->SetInputConnection(m_PolyDataCollection->GetOutputPort());
#else
		transformFilter->SetInput(m_PolyDataCollection->GetOutput());
#endif
		transform->Scale(scale,scale,scale);
		transformFilter->SetTransform(transform);

#if VTK_MAJOR_VERSION>=6
		writer->SetInputConnection(transformFilter->GetOutputPort());
#else
		writer->SetInput(transformFilter->GetPolyDataOutput());
#endif
		writer->Write();

		transform->Delete();
		transformFilter->Delete();
	}

	writer->Delete();
}

void VTKPrimitives::WritePolyData2STL(const char* filename, double scale)
{
	std::cout << "VTKPrimitives::WritePolyData2STL: Dump to stl file: " << filename << " -- Using scale: " << scale << std::endl;

	vtkTriangleFilter* filter = vtkTriangleFilter::New();

#if VTK_MAJOR_VERSION>=6
	filter->SetInputConnection(m_PolyDataCollection->GetOutputPort());
#else
	filter->SetInput(m_PolyDataCollection->GetOutput());
#endif
	vtkSTLWriter* writer  = vtkSTLWriter::New();
	writer->SetFileName(filename);

	if (scale==1.0)
	{
		writer->SetInputConnection(filter->GetOutputPort());
		writer->Write();
	}
	else
	{
		vtkTransform *transform = vtkTransform::New();
		vtkTransformFilter *transformFilter = vtkTransformFilter::New();

		transformFilter->SetInputConnection(filter->GetOutputPort());
		transform->Scale(scale,scale,scale);
		transformFilter->SetTransform(transform);

#if VTK_MAJOR_VERSION>=6
		writer->SetInputConnection(transformFilter->GetOutputPort());
#else
		writer->SetInput(transformFilter->GetPolyDataOutput());
#endif
		writer->Write();

		transform->Delete();
		transformFilter->Delete();
	}

	filter->Delete();
	writer->Delete();
}

void VTKPrimitives::WritePolyData2PLY(const char* filename, double scale)
{
	std::cout << "VTKPrimitives::WritePolyData2PLY: Dump to ply file: " << filename << " -- Using scale: " << scale << std::endl;

	vtkTriangleFilter* filter = vtkTriangleFilter::New();

#if VTK_MAJOR_VERSION>=6
	filter->SetInputConnection(m_PolyDataCollection->GetOutputPort());
#else
	filter->SetInput(m_PolyDataCollection->GetOutput());
#endif
	
	vtkPLYWriter* writer  = vtkPLYWriter::New();
	writer->SetFileName(filename);

	if (scale==1.0)
	{
		writer->SetInputConnection(filter->GetOutputPort());
		writer->Write();
	}
	else
	{
		vtkTransform *transform = vtkTransform::New();
		vtkTransformFilter *transformFilter = vtkTransformFilter::New();

		transformFilter->SetInputConnection(filter->GetOutputPort());
		transform->Scale(scale,scale,scale);
		transformFilter->SetTransform(transform);

#if VTK_MAJOR_VERSION>=6
		writer->SetInputConnection(transformFilter->GetOutputPort());
#else
		writer->SetInput(transformFilter->GetPolyDataOutput());
#endif
		writer->Write();

		transform->Delete();
		transformFilter->Delete();
	}

	filter->Delete();
	writer->Delete();
}


double VTKPrimitives::VectorAngel(double dV1_1, double dV1_2, double dV1_3, double dV2_1, double dV2_2, double dV2_3)
{
	double angel=0,dV1L,dV2L;
	double scalarP;
	dV1L=sqrt(dV1_1*dV1_1+dV1_2*dV1_2+dV1_3*dV1_3);
	dV2L=sqrt(dV2_1*dV2_1+dV2_2*dV2_2+dV2_3*dV2_3);
	scalarP=dV1_1*dV2_1+dV1_2*dV2_2+dV1_3*dV2_3;
	if ((dV1L*dV2L)==0) return 0;
	angel=scalarP/(dV1L*dV2L);
	if (angel>1) angel=0.0;
	else if (angel<-1) angel=180.0;
	else angel=acos(angel)*180/PI;
	return angel;
}

