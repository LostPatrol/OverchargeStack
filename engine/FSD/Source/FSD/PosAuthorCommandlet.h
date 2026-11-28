// Declare the reflected stock endpoints used by the cooked graphs and their editor author.
#pragma once

#include "Commandlets/Commandlet.h"
#include "Components/ActorComponent.h"
#include "Engine/DataAsset.h"
#include "PosAuthorCommandlet.generated.h"

UCLASS(BlueprintType)
class UPawnAffliction : public UDataAsset
{
    GENERATED_BODY()
};

UCLASS(Abstract, Blueprintable, EditInlineNew)
class UStatusEffect : public UObject
{
    GENERATED_BODY()

public:
    // Change the duration of the owned runtime instance only.
    UPROPERTY(BlueprintReadWrite, EditAnywhere)
    float Duration = 0.0f;

    // Read the unmodified duration configured for one canister.
    UFUNCTION(BlueprintCallable, BlueprintPure)
    static float GetStatusEffectDuration(TSubclassOf<UStatusEffect> StatusEffect);
};

USTRUCT(BlueprintType)
struct FActiveStatusEffect
{
    GENERATED_BODY()

    // The clock only counts applications. It never reads or writes their owners.
    UPROPERTY(BlueprintReadWrite, Transient)
    TWeakObjectPtr<AActor> Owner;
};

USTRUCT(BlueprintType)
struct FActiveStatusEffectBank
{
    GENERATED_BODY()

    // Match native reflected fields. The graph reads references by field name.
    UPROPERTY(BlueprintReadWrite, Transient)
    UStatusEffect* Key = nullptr;

    UPROPERTY(BlueprintReadWrite, Transient)
    UStatusEffect* ActiveEffect = nullptr;

    UPROPERTY(BlueprintReadWrite, Transient)
    TArray<FActiveStatusEffect> Effects;
};

UCLASS(Blueprintable, meta=(BlueprintSpawnableComponent))
class UStatusEffectsComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    // Read the original active records to detect removal by native player cleanup.
    UPROPERTY(BlueprintReadWrite, Transient)
    TArray<FActiveStatusEffectBank> ActiveStatusEffects;

    // Keep the original operation available if the extension cannot be applied.
    UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable)
    static bool TryPushActiveStatusEffect(TSubclassOf<UStatusEffect> StatusEffect, AActor* Target, AActor* Owner);

    // Create and own a separate copy of the stock effect for this player.
    UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable)
    static UStatusEffect* CreateStatusEffectInstance(TSubclassOf<UStatusEffect> StatusEffect, UObject* Owner);

    // Apply all stock modifiers and native replication together.
    UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable)
    bool PushActiveStatusEffectInstance(UStatusEffect* StatusEffect, AActor* Owner);

    // End only the mod's own instance.
    UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable)
    bool PopActiveStatusEffectInstance(UStatusEffect* StatusEffect, AActor* Owner);
};

UCLASS()
class UPosAuthorCommandlet : public UCommandlet
{
    GENERATED_BODY()

public:
    // Generate the library and player component as standalone Blueprint assets.
    virtual int32 Main(const FString& Params) override;
};
