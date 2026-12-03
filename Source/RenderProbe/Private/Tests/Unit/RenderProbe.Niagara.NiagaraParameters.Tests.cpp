// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "Dom/JsonValue.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "Math/Vector4.h"
#include "NiagaraTypes.h"
#include "NiagaraVariant.h"
#include "RenderProbeJob.h"
#include "RenderProbeNiagaraParameters.h"
#include "Templates/SharedPointer.h"
#include "UObject/Class.h"
#include "UObject/Package.h"

#if WITH_AUTOMATION_TESTS

#include "CQTest.h"

namespace RenderProbeNiagaraParametersTests
{

static constexpr const TCHAR* MaterialPath = TEXT("material");
static constexpr const TCHAR* PackagePath = TEXT("package");
static constexpr const TCHAR* MissingPath = TEXT("missing");
static constexpr const TCHAR* LowToleranceName = TEXT("Low");
static constexpr const TCHAR* UnknownEnumName = TEXT("NotAnEntry");
static constexpr double HalfValue = 0.5;
static constexpr double SevenValue = 7.0;
static constexpr double FractionalValue = 2.5;
static constexpr double OutOfEnumRangeValue = 99.0;
static constexpr float FloatTolerance = 1e-6f;

static UObject* ResolveTestAsset(const FString& Path)
{
	if (Path == MaterialPath)
	{
		return UMaterial::GetDefaultMaterial(MD_Surface);
	}
	if (Path == PackagePath)
	{
		return GetTransientPackage();
	}
	return nullptr;
}

static TValueOrError<FNiagaraVariant, FString> Convert(const FNiagaraTypeDefinition& Type, const FJsonValue& Value)
{
	return RenderProbeNiagaraParameters::ToVariant(Type, Value, [](const FString& Path) { return ResolveTestAsset(Path); });
}

static TSharedRef<FJsonValue> MakeNumbers(std::initializer_list<double> Numbers)
{
	TArray<TSharedPtr<FJsonValue>> Elements;
	for (const double Number : Numbers)
	{
		Elements.Add(MakeShared<FJsonValueNumber>(Number));
	}
	return MakeShared<FJsonValueArray>(Elements);
}

TEST_CLASS(RenderProbeNiagaraParameterConversion, "RenderProbe.Unit.Niagara")
{
	TEST_METHOD(FloatTakesNumberAndRejectsString)
	{
		const TValueOrError<FNiagaraVariant, FString> Value = Convert(FNiagaraTypeDefinition::GetFloatDef(), FJsonValueNumber(HalfValue));
		ASSERT_THAT(IsTrue(Value.HasValue()));
		ASSERT_THAT(IsNear(0.5f, Value.GetValue().GetBytesValue<float>(FNiagaraTypeDefinition::GetFloatDef()), FloatTolerance));
		ASSERT_THAT(IsTrue(Convert(FNiagaraTypeDefinition::GetFloatDef(), FJsonValueString(TEXT("0.5"))).HasError()));
	}

	TEST_METHOD(IntTakesWholeNumberAndRejectsFraction)
	{
		const TValueOrError<FNiagaraVariant, FString> Value = Convert(FNiagaraTypeDefinition::GetIntDef(), FJsonValueNumber(SevenValue));
		ASSERT_THAT(IsTrue(Value.HasValue()));
		ASSERT_THAT(AreEqual(7, Value.GetValue().GetBytesValue<int32>(FNiagaraTypeDefinition::GetIntDef())));
		ASSERT_THAT(IsTrue(Convert(FNiagaraTypeDefinition::GetIntDef(), FJsonValueNumber(FractionalValue)).HasError()));
	}

	TEST_METHOD(BoolTakesBooleanAndRejectsNumber)
	{
		const TValueOrError<FNiagaraVariant, FString> Value = Convert(FNiagaraTypeDefinition::GetBoolDef(), FJsonValueBoolean(true));
		ASSERT_THAT(IsTrue(Value.HasValue()));
		ASSERT_THAT(IsTrue(Value.GetValue().GetBytesValue<FNiagaraBool>(FNiagaraTypeDefinition::GetBoolDef()).GetValue()));
		ASSERT_THAT(IsTrue(Convert(FNiagaraTypeDefinition::GetBoolDef(), FJsonValueNumber(1.0)).HasError()));
	}

	TEST_METHOD(VectorsTakeArraysOfTheirLength)
	{
		const TValueOrError<FNiagaraVariant, FString> Vec2 = Convert(FNiagaraTypeDefinition::GetVec2Def(), *MakeNumbers({ 1.0, 2.0 }));
		ASSERT_THAT(IsTrue(Vec2.HasValue()));
		ASSERT_THAT(IsTrue(Vec2.GetValue().GetBytesValue<FVector2f>(FNiagaraTypeDefinition::GetVec2Def()) == FVector2f(1.f, 2.f)));

		const TValueOrError<FNiagaraVariant, FString> Vec3 = Convert(FNiagaraTypeDefinition::GetVec3Def(), *MakeNumbers({ 1.0, 2.0, 3.0 }));
		ASSERT_THAT(IsTrue(Vec3.HasValue()));
		ASSERT_THAT(IsTrue(Vec3.GetValue().GetBytesValue<FVector3f>(FNiagaraTypeDefinition::GetVec3Def()) == FVector3f(1.f, 2.f, 3.f)));

		const TValueOrError<FNiagaraVariant, FString> Position = Convert(FNiagaraTypeDefinition::GetPositionDef(), *MakeNumbers({ 4.0, 5.0, 6.0 }));
		ASSERT_THAT(IsTrue(Position.HasValue()));
		ASSERT_THAT(IsTrue(Position.GetValue().GetBytesValue<FVector3f>(FNiagaraTypeDefinition::GetPositionDef()) == FVector3f(4.f, 5.f, 6.f)));

		const TValueOrError<FNiagaraVariant, FString> Vec4 = Convert(FNiagaraTypeDefinition::GetVec4Def(), *MakeNumbers({ 1.0, 2.0, 3.0, 4.0 }));
		ASSERT_THAT(IsTrue(Vec4.HasValue()));
		ASSERT_THAT(IsTrue(Vec4.GetValue().GetBytesValue<FVector4f>(FNiagaraTypeDefinition::GetVec4Def()) == FVector4f(1.f, 2.f, 3.f, 4.f)));
	}

	TEST_METHOD(VectorsRejectWrongLengthOrNonNumbers)
	{
		ASSERT_THAT(IsTrue(Convert(FNiagaraTypeDefinition::GetVec3Def(), *MakeNumbers({ 1.0, 2.0 })).HasError()));
		ASSERT_THAT(IsTrue(Convert(FNiagaraTypeDefinition::GetVec2Def(), FJsonValueNumber(1.0)).HasError()));
		TArray<TSharedPtr<FJsonValue>> Mixed;
		Mixed.Add(MakeShared<FJsonValueNumber>(1.0));
		Mixed.Add(MakeShared<FJsonValueString>(TEXT("2")));
		ASSERT_THAT(IsTrue(Convert(FNiagaraTypeDefinition::GetVec2Def(), FJsonValueArray(Mixed)).HasError()));
	}

	TEST_METHOD(ColorTakesRgbWithOpaqueAlphaOrRgba)
	{
		const TValueOrError<FNiagaraVariant, FString> Rgb = Convert(FNiagaraTypeDefinition::GetColorDef(), *MakeNumbers({ 1.0, 0.5, 0.0 }));
		ASSERT_THAT(IsTrue(Rgb.HasValue()));
		ASSERT_THAT(IsTrue(Rgb.GetValue().GetBytesValue<FLinearColor>(FNiagaraTypeDefinition::GetColorDef()) == FLinearColor(1.f, 0.5f, 0.f, 1.f)));

		const TValueOrError<FNiagaraVariant, FString> Rgba = Convert(FNiagaraTypeDefinition::GetColorDef(), *MakeNumbers({ 1.0, 0.5, 0.0, 0.25 }));
		ASSERT_THAT(IsTrue(Rgba.HasValue()));
		ASSERT_THAT(IsTrue(Rgba.GetValue().GetBytesValue<FLinearColor>(FNiagaraTypeDefinition::GetColorDef()) == FLinearColor(1.f, 0.5f, 0.f, 0.25f)));

		ASSERT_THAT(IsTrue(Convert(FNiagaraTypeDefinition::GetColorDef(), *MakeNumbers({ 1.0, 0.5 })).HasError()));
	}

	TEST_METHOD(EnumTakesEntryNameOrValueAndRejectsOthers)
	{
		const FNiagaraTypeDefinition EnumType(StaticEnum<ERenderProbeTolerance>());
		const TValueOrError<FNiagaraVariant, FString> ByName = Convert(EnumType, FJsonValueString(LowToleranceName));
		ASSERT_THAT(IsTrue(ByName.HasValue()));
		ASSERT_THAT(AreEqual(static_cast<int32>(ERenderProbeTolerance::Low), ByName.GetValue().GetBytesValue<int32>(EnumType)));

		const TValueOrError<FNiagaraVariant, FString> ByValue = Convert(EnumType, FJsonValueNumber(static_cast<double>(ERenderProbeTolerance::Colors)));
		ASSERT_THAT(IsTrue(ByValue.HasValue()));
		ASSERT_THAT(AreEqual(static_cast<int32>(ERenderProbeTolerance::Colors), ByValue.GetValue().GetBytesValue<int32>(EnumType)));

		ASSERT_THAT(IsTrue(Convert(EnumType, FJsonValueString(UnknownEnumName)).HasError()));
		ASSERT_THAT(IsTrue(Convert(EnumType, FJsonValueNumber(OutOfEnumRangeValue)).HasError()));
	}

	TEST_METHOD(MaterialTakesPathOfMaterialOnly)
	{
		const TValueOrError<FNiagaraVariant, FString> Material = Convert(FNiagaraTypeDefinition::GetUMaterialDef(), FJsonValueString(MaterialPath));
		ASSERT_THAT(IsTrue(Material.HasValue()));
		ASSERT_THAT(IsTrue(Material.GetValue().GetUObject() == UMaterial::GetDefaultMaterial(MD_Surface)));

		ASSERT_THAT(IsTrue(Convert(FNiagaraTypeDefinition::GetUMaterialDef(), FJsonValueString(PackagePath)).HasError()));
		ASSERT_THAT(IsTrue(Convert(FNiagaraTypeDefinition::GetUMaterialDef(), FJsonValueString(MissingPath)).HasError()));
	}

	TEST_METHOD(ObjectTakesPathOfAnyAsset)
	{
		const TValueOrError<FNiagaraVariant, FString> Object = Convert(FNiagaraTypeDefinition::GetUObjectDef(), FJsonValueString(PackagePath));
		ASSERT_THAT(IsTrue(Object.HasValue()));
		ASSERT_THAT(IsTrue(Object.GetValue().GetUObject() == GetTransientPackage()));
	}

	TEST_METHOD(UnsupportedTypesAreRejected)
	{
		ASSERT_THAT(IsTrue(Convert(FNiagaraTypeDefinition::GetQuatDef(), *MakeNumbers({ 0.0, 0.0, 0.0, 1.0 })).HasError()));
		ASSERT_THAT(IsTrue(Convert(FNiagaraTypeDefinition::GetMatrix4Def(), *MakeNumbers({ 1.0 })).HasError()));
	}
};

}

#endif
