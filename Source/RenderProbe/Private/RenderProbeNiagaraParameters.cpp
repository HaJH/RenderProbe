// Copyright 2026 Jeonghyeon Ha. All Rights Reserved.

#include "RenderProbeNiagaraParameters.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "Math/Vector4.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraParameterStore.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Class.h"

namespace RenderProbeNiagaraParametersLocal
{
	static constexpr int32 Vec2Length = 2;
	static constexpr int32 Vec3Length = 3;
	static constexpr int32 Vec4Length = 4;
	static constexpr int32 RgbLength = 3;
	static constexpr int32 RgbaLength = 4;
	static constexpr float OpaqueAlpha = 1.f;
	static constexpr const TCHAR* ExpectsNumber = TEXT("expects a number");
	static constexpr const TCHAR* ExpectsWholeNumber = TEXT("expects a whole number in the int32 range");
	static constexpr const TCHAR* ExpectsBool = TEXT("expects true or false");
	static constexpr TCHAR ExpectsNumbersFormat[] = TEXT("expects an array of %d numbers");
	static constexpr const TCHAR* ExpectsColor = TEXT("expects an array of 3 (RGB) or 4 (RGBA) numbers");
	static constexpr TCHAR ExpectsEnumFormat[] = TEXT("expects an entry name or a value of enum %s");
	static constexpr TCHAR ExpectsAssetFormat[] = TEXT("expects the path of a %s asset");
	static constexpr TCHAR UnsupportedTypeFormat[] = TEXT("has type %s, which a job cannot set");
	static constexpr TCHAR ParameterDetailFormat[] = TEXT("user parameter '%s' (type %s) %s; got %s");
	static constexpr TCHAR MissingParameterFormat[] = TEXT("%s has no user parameter '%s'; got %s");
	static constexpr const TCHAR* UserNamespacePrefix = TEXT("User.");

	static FName ToUserName(const FString& Name)
	{
		return FName(Name.StartsWith(UserNamespacePrefix, ESearchCase::IgnoreCase) ? Name : UserNamespacePrefix + Name);
	}

	static bool ReadNumber(const FJsonValue& Value, double& OutNumber)
	{
		if (Value.Type != EJson::Number)
		{
			return false;
		}
		OutNumber = Value.AsNumber();
		return true;
	}

	static bool ReadNumbers(const FJsonValue& Value, const int32 Length, TArray<float>& OutNumbers)
	{
		if (Value.Type != EJson::Array || Value.AsArray().Num() != Length)
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Element : Value.AsArray())
		{
			double Number = 0.0;
			if (!Element.IsValid() || !ReadNumber(*Element, Number))
			{
				return false;
			}
			OutNumbers.Add(static_cast<float>(Number));
		}
		return true;
	}

	static bool ReadWholeNumber(const FJsonValue& Value, int32& OutNumber)
	{
		double Number = 0.0;
		if (!ReadNumber(Value, Number) || Number != FMath::RoundToDouble(Number)
			|| Number < TNumericLimits<int32>::Min() || Number > TNumericLimits<int32>::Max())
		{
			return false;
		}
		OutNumber = static_cast<int32>(Number);
		return true;
	}

	template <typename ValueType>
	static FNiagaraVariant MakeBytes(const ValueType& Value)
	{
		return FNiagaraVariant(&Value, static_cast<int32>(sizeof(ValueType)));
	}

	static TValueOrError<FNiagaraVariant, FString> ToVector(const FJsonValue& Value, const int32 Length)
	{
		TArray<float> Numbers;
		if (!ReadNumbers(Value, Length, Numbers))
		{
			return MakeError(FString::Printf(ExpectsNumbersFormat, Length));
		}
		switch (Length)
		{
		case Vec2Length:
			return MakeValue(MakeBytes(FVector2f(Numbers[0], Numbers[1])));
		case Vec3Length:
			return MakeValue(MakeBytes(FVector3f(Numbers[0], Numbers[1], Numbers[2])));
		case Vec4Length:
			return MakeValue(MakeBytes(FVector4f(Numbers[0], Numbers[1], Numbers[2], Numbers[3])));
		}
		checkNoEntry();
		return MakeError(FString());
	}

	static TValueOrError<FNiagaraVariant, FString> ToColor(const FJsonValue& Value)
	{
		TArray<float> Numbers;
		if (!ReadNumbers(Value, RgbLength, Numbers) && !ReadNumbers(Value, RgbaLength, Numbers))
		{
			return MakeError(FString(ExpectsColor));
		}
		const float Alpha = Numbers.Num() == RgbaLength ? Numbers[3] : OpaqueAlpha;
		return MakeValue(MakeBytes(FLinearColor(Numbers[0], Numbers[1], Numbers[2], Alpha)));
	}

	static TValueOrError<FNiagaraVariant, FString> ToEnum(const UEnum& Enum, const FJsonValue& Value)
	{
		const FString Expected = FString::Printf(ExpectsEnumFormat, *Enum.GetName());
		int32 EnumValue = 0;
		if (Value.Type == EJson::String)
		{
			const int32 Index = Enum.GetIndexByNameString(Value.AsString());
			if (Index == INDEX_NONE)
			{
				return MakeError(Expected);
			}
			EnumValue = static_cast<int32>(Enum.GetValueByIndex(Index));
		}
		else if (!ReadWholeNumber(Value, EnumValue) || !Enum.IsValidEnumValue(EnumValue))
		{
			return MakeError(Expected);
		}
		return MakeValue(MakeBytes(EnumValue));
	}

	static bool IsSettableObjectType(const FNiagaraTypeDefinition& Type)
	{
		return Type.IsSameBaseDefinition(FNiagaraTypeDefinition::GetUObjectDef())
			|| Type.IsSameBaseDefinition(FNiagaraTypeDefinition::GetUMaterialDef())
			|| Type.IsSameBaseDefinition(FNiagaraTypeDefinition::GetUStaticMeshDef())
			|| Type.IsSameBaseDefinition(FNiagaraTypeDefinition::GetUTextureDef());
	}

	static TValueOrError<FNiagaraVariant, FString> ToObject(const FNiagaraTypeDefinition& Type, const FJsonValue& Value,
		const RenderProbeNiagaraParameters::FResolveAsset ResolveAsset)
	{
		const UClass* Class = Type.GetClass();
		const FString Expected = FString::Printf(ExpectsAssetFormat, *Class->GetName());
		if (Value.Type != EJson::String)
		{
			return MakeError(Expected);
		}
		UObject* Asset = ResolveAsset(Value.AsString());
		if (!Asset || !Asset->IsA(Class))
		{
			return MakeError(Expected);
		}
		return MakeValue(FNiagaraVariant(TObjectPtr<UObject>(Asset)));
	}

	static FString ToJsonText(const TSharedPtr<FJsonValue>& Value)
	{
		FString Text;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
		FJsonSerializer::Serialize(Value, FString(), Writer);
		return Text;
	}

	static FRenderProbeDiagnostic MakeDiagnostic(FString Detail)
	{
		return FRenderProbeDiagnostic::Make(ERenderProbeDiagnosticKind::InvalidNiagaraParameter, FString(), MoveTemp(Detail));
	}
}

namespace RenderProbeNiagaraParameters
{
	TValueOrError<FNiagaraVariant, FString> ToVariant(const FNiagaraTypeDefinition& Type, const FJsonValue& Value, const FResolveAsset ResolveAsset)
	{
		using namespace RenderProbeNiagaraParametersLocal;

		if (Type.IsSameBaseDefinition(FNiagaraTypeDefinition::GetFloatDef()))
		{
			double Number = 0.0;
			if (!ReadNumber(Value, Number))
			{
				return MakeError(FString(ExpectsNumber));
			}
			return MakeValue(MakeBytes(static_cast<float>(Number)));
		}
		if (Type.IsSameBaseDefinition(FNiagaraTypeDefinition::GetIntDef()))
		{
			int32 Number = 0;
			if (!ReadWholeNumber(Value, Number))
			{
				return MakeError(FString(ExpectsWholeNumber));
			}
			return MakeValue(MakeBytes(Number));
		}
		if (Type.IsSameBaseDefinition(FNiagaraTypeDefinition::GetBoolDef()))
		{
			if (Value.Type != EJson::Boolean)
			{
				return MakeError(FString(ExpectsBool));
			}
			return MakeValue(MakeBytes(FNiagaraBool(Value.AsBool())));
		}
		if (Type.IsSameBaseDefinition(FNiagaraTypeDefinition::GetVec2Def()))
		{
			return ToVector(Value, Vec2Length);
		}
		if (Type.IsSameBaseDefinition(FNiagaraTypeDefinition::GetVec3Def()) || Type.IsSameBaseDefinition(FNiagaraTypeDefinition::GetPositionDef()))
		{
			return ToVector(Value, Vec3Length);
		}
		if (Type.IsSameBaseDefinition(FNiagaraTypeDefinition::GetVec4Def()))
		{
			return ToVector(Value, Vec4Length);
		}
		if (Type.IsSameBaseDefinition(FNiagaraTypeDefinition::GetColorDef()))
		{
			return ToColor(Value);
		}
		if (const UEnum* Enum = Type.GetEnum())
		{
			return ToEnum(*Enum, Value);
		}
		if (IsSettableObjectType(Type))
		{
			return ToObject(Type, Value, ResolveAsset);
		}
		return MakeError(FString::Printf(UnsupportedTypeFormat, *Type.GetName()));
	}

	TValueOrError<TArray<FRenderProbeNiagaraParameterValue>, FRenderProbeDiagnostic> Resolve(const UNiagaraSystem& System, const FJsonObject& Parameters,
		const FResolveAsset ResolveAsset)
	{
		using namespace RenderProbeNiagaraParametersLocal;

		const TArrayView<const FNiagaraVariableWithOffset> UserVariables = System.GetExposedParameters().ReadParameterVariables();
		TArray<FRenderProbeNiagaraParameterValue> Values;
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Parameter : Parameters.Values)
		{
			const FName UserName = ToUserName(Parameter.Key);
			const FNiagaraVariableWithOffset* UserVariable = UserVariables.FindByPredicate([&UserName](const FNiagaraVariableWithOffset& Candidate)
			{
				return Candidate.GetName() == UserName;
			});
			check(Parameter.Value.IsValid());
			if (!UserVariable)
			{
				return MakeError(MakeDiagnostic(FString::Printf(MissingParameterFormat, *System.GetPathName(), *Parameter.Key, *ToJsonText(Parameter.Value))));
			}

			TValueOrError<FNiagaraVariant, FString> Value = ToVariant(UserVariable->GetType(), *Parameter.Value, ResolveAsset);
			if (Value.HasError())
			{
				return MakeError(MakeDiagnostic(FString::Printf(ParameterDetailFormat, *Parameter.Key, *UserVariable->GetType().GetName(),
					*Value.GetError(), *ToJsonText(Parameter.Value))));
			}
			Values.Add({ FNiagaraVariableBase(*UserVariable), Value.StealValue() });
		}
		return MakeValue(MoveTemp(Values));
	}

	void Apply(UNiagaraComponent& Component, const TArray<FRenderProbeNiagaraParameterValue>& Values)
	{
		for (const FRenderProbeNiagaraParameterValue& Value : Values)
		{
			Component.SetParameterOverride(Value.Variable, Value.Value);
		}
	}
}
