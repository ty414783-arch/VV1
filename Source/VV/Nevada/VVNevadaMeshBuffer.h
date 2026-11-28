// Shared Nevada tile geometry in local centimetres. Owns no world or tick state.
#pragma once

#include "Engine/CollisionProfile.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

namespace VVNevadaMesh
{
	struct FMesh
	{
		TArray<FVector> Vertices;
		TArray<int32> Triangles;
		TArray<FVector> Normals;
		TArray<FVector2D> UV;
		TArray<FLinearColor> Colors;

		void Add(FVector Point, FVector Normal, FVector2D UV0, FLinearColor Color = FLinearColor::White)
		{
			Vertices.Add(Point);
			Normals.Add(Normal);
			UV.Add(UV0);
			Colors.Add(Color);
		}

		void Quad(int32 A, int32 B, int32 C, int32 D)
		{
			Triangles.Append({ A, B, C, A, C, D });
		}

		bool Submit(UProceduralMeshComponent& Mesh, int32 Section, bool bCollision, UMaterialInterface* Material) const
		{
			if (Triangles.IsEmpty()) return false;
			Mesh.CreateMeshSection_LinearColor(Section, Vertices, Triangles, Normals, UV, Colors, {}, bCollision, false);
			if (Material) Mesh.SetMaterial(Section, Material);
			return true;
		}
	};

	inline UProceduralMeshComponent* NewMesh(AActor& Owner, FVector2D Origin, bool bCollision)
	{
		UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(&Owner, NAME_None, RF_Transient);
		Mesh->SetupAttachment(Owner.GetRootComponent());
		Mesh->SetRelativeLocation(FVector(Origin, 0.0));
		Mesh->bUseAsyncCooking = false;
		Mesh->bUseComplexAsSimpleCollision = bCollision;
		Mesh->SetCanEverAffectNavigation(false);
		Mesh->SetGenerateOverlapEvents(false);
		Mesh->SetCastShadow(false);
		Mesh->SetCollisionProfileName(bCollision ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
		if (!bCollision) Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return Mesh;
	}

}
