// Author the host's canister grant and per-player timer as cooked Blueprints.
#include "OverchargeStackAuthorCommandlet.h"

#include "Blueprint/SlateBlueprintLibrary.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Engine/Blueprint.h"
#include "Engine/Font.h"
#include "Engine/TargetPoint.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "K2Node_BreakStruct.h"
#include "K2Node_CallArrayFunction.h"
#include "K2Node_CallFunction.h"
#include "K2Node_ClassDynamicCast.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_Event.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_Message.h"
#include "K2Node_Self.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet/KismetArrayLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet/KismetStringLibrary.h"
#include "Kismet/KismetTextLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "KismetCompiler.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"
#include "UObject/Interface.h"
#include "WidgetBlueprint.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, FSD, "FSD");

// The stock executable supplies the real definitions at game runtime.
float UStatusEffect::GetStatusEffectDuration(TSubclassOf<UStatusEffect>) { return 0.0f; }

// The cooked library calls this stock path when it cannot start a timed grant.
bool UStatusEffectsComponent::TryPushActiveStatusEffect(TSubclassOf<UStatusEffect>, AActor*, AActor*) { return false; }

// Compile an exact reference to the game's instance factory.
UStatusEffect* UStatusEffectsComponent::CreateStatusEffectInstance(TSubclassOf<UStatusEffect>, UObject*) { return nullptr; }

// Compile an exact reference to the game's effect application.
bool UStatusEffectsComponent::PushActiveStatusEffectInstance(UStatusEffect*, AActor*) { return false; }

namespace
{
// The canister imports the library by this package path and function name.
constexpr TCHAR Mount[] = TEXT("/Game/OverchargeStack/");
constexpr TCHAR LibraryName[] = TEXT("BPL_OverchargeStack");
constexpr TCHAR ClockName[] = TEXT("BP_OverchargeClock");
constexpr TCHAR GrantFunction[] = TEXT("TryPushActiveStatusEffect");
constexpr TCHAR ChargeFunction[] = TEXT("AddCharge");
constexpr TCHAR TimerFunction[] = TEXT("ConsumeInterval");
constexpr TCHAR ActiveFunction[] = TEXT("HasOwnedOvercharge");
// Number of full or partial stock intervals still owned by this clock.
constexpr TCHAR ChargeCount[] = TEXT("IntervalsRemaining");
// Per-pawn writable stock instance used for timed native applications.
constexpr TCHAR ActiveInstance[] = TEXT("ActiveOvercharge");
// A native bank keeps its original key even after its last application expires.
constexpr TCHAR BankKey[] = TEXT("OverchargeBankKey");
// Game-time deadline and original single-can duration for the current chain.
constexpr TCHAR Deadline[] = TEXT("OverchargeDeadline");
constexpr TCHAR Interval[] = TEXT("CanisterInterval");
// Store each recipient's grant on the short-lived canister that delivered it.
constexpr TCHAR PickupTagPrefix[] = TEXT("OverchargeStack.Granted.");

// Set up a typed K2 input, output, or object member.
FEdGraphPinType Type(FName Category, UClass* Class = nullptr)
{
    FEdGraphPinType Result;
    Result.PinCategory = Category;
    Result.PinSubCategoryObject = Class;
    return Result;
}

// Find a reflected graph pin and report errors while authoring.
UEdGraphPin* Pin(UEdGraphNode* Node, const TCHAR* Name)
{
    auto* Result = Node->FindPin(FName(Name));
    checkf(Result, TEXT("Missing %s on %s"), Name, *Node->GetName());
    return Result;
}

// Use the K2 schema to check connection types and resolve derived pin types.
void Wire(UEdGraphPin* From, UEdGraphPin* To)
{
    checkf(GetDefault<UEdGraphSchema_K2>()->TryCreateConnection(From, To), TEXT("Cannot wire %s to %s"),
        *From->PinName.ToString(), *To->PinName.ToString());
}

// Connect an output to a named input pin.
void Wire(UEdGraphPin* From, UEdGraphNode* To, const TCHAR* Name) { Wire(From, Pin(To, Name)); }

// Add and place a node in a generated graph.
template<class T>
T* Node(UEdGraph* Graph)
{
    auto* Item = NewObject<T>(Graph);
    Graph->AddNode(Item, false, false);
    Item->CreateNewGuid();
    Item->NodePosX = (Graph->Nodes.Num() % 7) * 360;
    Item->NodePosY = (Graph->Nodes.Num() / 7) * 220;
    return Item;
}

// Add a call to a known reflected function.
UK2Node_CallFunction* Call(UEdGraph* Graph, UClass* Class, const TCHAR* Name, UEdGraphPin* Exec = nullptr)
{
    const auto* Function = Class->FindFunctionByName(FName(Name));
    checkf(Function, TEXT("Missing %s.%s"), *Class->GetName(), Name);
    auto* Item = Node<UK2Node_CallFunction>(Graph);
    Item->SetFromFunction(Function);
    Item->AllocateDefaultPins();
    if (Exec) { Wire(Exec, Item, TEXT("execute")); }
    return Item;
}

// Branch before evaluating actions that require valid state.
UK2Node_IfThenElse* Branch(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Condition)
{
    auto* Item = Node<UK2Node_IfThenElse>(Graph);
    Item->AllocateDefaultPins();
    Wire(Exec, Item, TEXT("execute"));
    Wire(Condition, Item, TEXT("Condition"));
    return Item;
}

// Create an explicit self target for stock context and timer functions.
UEdGraphPin* Self(UEdGraph* Graph)
{
    auto* Item = Node<UK2Node_Self>(Graph);
    Item->AllocateDefaultPins();
    return Pin(Item, TEXT("self"));
}

// Read state on this component or one exposed native object field.
UEdGraphPin* Read(UEdGraph* Graph, const TCHAR* Name, UClass* Class = nullptr, UEdGraphPin* Target = nullptr)
{
    auto* Item = Node<UK2Node_VariableGet>(Graph);
    if (Class) { Item->VariableReference.SetExternalMember(FName(Name), Class); }
    else { Item->VariableReference.SetSelfMember(FName(Name)); }
    Item->AllocateDefaultPins();
    if (Target) { Wire(Target, Item, TEXT("self")); }
    return Pin(Item, Name);
}

// Set node state or a Blueprint-writable field on a stock runtime instance.
UK2Node_VariableSet* Assign(UEdGraph* Graph, UEdGraphPin* Exec, const TCHAR* Name, UEdGraphPin* Value = nullptr,
    UClass* Class = nullptr, UEdGraphPin* Target = nullptr)
{
    auto* Item = Node<UK2Node_VariableSet>(Graph);
    if (Class) { Item->VariableReference.SetExternalMember(FName(Name), Class); }
    else { Item->VariableReference.SetSelfMember(FName(Name)); }
    Item->AllocateDefaultPins();
    Wire(Exec, Item, TEXT("execute"));
    if (Value) { Wire(Value, Item, Name); }
    if (Target) { Wire(Target, Item, TEXT("self")); }
    return Item;
}

// Test whether a Blueprint object can be used as a call target.
UEdGraphPin* Valid(UEdGraph* Graph, UEdGraphPin* Object)
{
    auto* Item = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("IsValid"));
    Wire(Object, Item, TEXT("Object"));
    return Pin(Item, TEXT("ReturnValue"));
}

// Resolve a component on the actual recipient without storing any replicated references.
UEdGraphPin* Component(UEdGraph* Graph, UEdGraphPin* Actor, UClass* Class)
{
    auto* Item = Call(Graph, AActor::StaticClass(), TEXT("GetComponentByClass"));
    Pin(Item, TEXT("ComponentClass"))->DefaultObject = Class;
    Item->PinDefaultValueChanged(Pin(Item, TEXT("ComponentClass")));
    Wire(Actor, Item, TEXT("self"));
    return Pin(Item, TEXT("ReturnValue"));
}

// Convert a generic actor component from a dynamic attachment call.
UEdGraphPin* CastTo(UEdGraph* Graph, UEdGraphPin* Object, UClass* Class)
{
    auto* Item = Node<UK2Node_DynamicCast>(Graph);
    Item->TargetType = Class;
    Item->SetPurity(true);
    Item->AllocateDefaultPins();
    Wire(Object, Item->GetCastSourcePin());
    return Item->GetCastResultPin();
}

// Add a two-input math or comparison operation with a literal right operand.
UEdGraphPin* Math(UEdGraph* Graph, const TCHAR* Function, UEdGraphPin* Left, const TCHAR* Right)
{
    auto* Item = Call(Graph, UKismetMathLibrary::StaticClass(), Function);
    Wire(Left, Item, TEXT("A"));
    Pin(Item, TEXT("B"))->DefaultValue = Right;
    return Pin(Item, TEXT("ReturnValue"));
}

// Create an independent function graph and return its entry node for adding parameters.
UK2Node_FunctionEntry* Function(UBlueprint* Blueprint, const TCHAR* Name)
{
    auto* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, FName(Name), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
    FBlueprintEditorUtils::AddFunctionGraph(Blueprint, Graph, true, static_cast<UClass*>(nullptr));
    TArray<UK2Node_FunctionEntry*> Entries;
    Graph->GetNodesOfClass(Entries);
    check(Entries.Num() == 1);
    return Entries[0];
}

// Add result nodes with identical signatures for success, failure, and forwarded stock results.
UK2Node_FunctionResult* BoolResult(UK2Node_FunctionEntry* Entry, bool Default, UK2Node_FunctionResult* Model = nullptr)
{
    auto* Item = Model ? Node<UK2Node_FunctionResult>(Entry->GetGraph()) : FBlueprintEditorUtils::FindOrCreateFunctionResultNode(Entry);
    if (Model)
    {
        Item->FunctionReference = Model->FunctionReference;
        Item->AllocateDefaultPins();
    }
    Pin(Item, TEXT("execute"))->BreakAllPinLinks();
    Item->CreateUserDefinedPin(TEXT("ReturnValue"), Type(UEdGraphSchema_K2::PC_Boolean), EGPD_Input)->DefaultValue = Default ? TEXT("true") : TEXT("false");
    return Item;
}

// Read the clock's owning pawn from the normal component API.
UEdGraphPin* ClockOwner(UEdGraph* Graph)
{
    return Pin(Call(Graph, UActorComponent::StaticClass(), TEXT("GetOwner")), TEXT("ReturnValue"));
}

// Add a stock lifecycle event to a local Blueprint graph.
UK2Node_Event* Lifecycle(UEdGraph* Graph, UClass* Class, const TCHAR* Name)
{
    auto* Entry = Node<UK2Node_Event>(Graph);
    Entry->EventReference.SetExternalMember(FName(Name), Class);
    Entry->bOverrideFunction = true;
    Entry->AllocateDefaultPins();
    return Entry;
}

#include "OverchargeStackHudTransport.inl"

// Read an operation with two dynamic operands from the stock math library.
UEdGraphPin* ClockMath(UEdGraph* Graph, const TCHAR* Name, UEdGraphPin* Left, UEdGraphPin* Right)
{
    auto* Op = Call(Graph, UKismetMathLibrary::StaticClass(), Name);
    Wire(Left, Op, TEXT("A"));
    Wire(Right, Op, TEXT("B"));
    return Pin(Op, TEXT("ReturnValue"));
}

// Get the same paused/dilated game time that drives stock durations and Blueprint timers.
UEdGraphPin* ClockTime(UEdGraph* Graph)
{
    auto* Now = Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetTimeSeconds"));
    Wire(Self(Graph), Now, TEXT("WorldContextObject"));
    return Pin(Now, TEXT("ReturnValue"));
}

// Use the accepted bank's real key; resolve by exact class only immediately after a new push.
UK2Node_CallFunction* CheckBank(UEdGraph* Graph, UEdGraphPin* Exec, bool Capture)
{
    auto* Check = Node<UK2Node_CallFunction>(Graph);
    Check->FunctionReference.SetSelfMember(FName(ActiveFunction));
    Check->AllocateDefaultPins();
    Wire(Exec, Check, TEXT("execute"));
    Pin(Check, TEXT("CaptureKey"))->DefaultValue = Capture ? TEXT("true") : TEXT("false");
    return Check;
}

// Only the writable instance gets a positive duration. The native bank handles removal and replication.
UK2Node_CallFunction* PushFor(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Instance, UEdGraphPin* Duration)
{
    auto* Set = Assign(Graph, Exec, TEXT("Duration"), Duration, UStatusEffect::StaticClass(), Instance);
    auto* Owner = ClockOwner(Graph);
    auto* Push = Call(Graph, UStatusEffectsComponent::StaticClass(), TEXT("PushActiveStatusEffectInstance"), Pin(Set, TEXT("then")));
    Wire(Component(Graph, Owner, UStatusEffectsComponent::StaticClass()), Push, TEXT("self"));
    Wire(Instance, Push, TEXT("StatusEffect"));
    Wire(Owner, Push, TEXT("Owner"));
    return Push;
}

// After a native death or effect removal, the next pickup must start a new interval.
void MakeActiveFunction(UBlueprint* Clock)
{
    auto* Entry = Function(Clock, ActiveFunction);
    auto* Graph = Entry->GetGraph();
    auto* Capture = Entry->CreateUserDefinedPin(TEXT("CaptureKey"), Type(UEdGraphSchema_K2::PC_Boolean), EGPD_Output);
    auto* Absent = BoolResult(Entry, false);
    auto* Present = BoolResult(Entry, true, Absent);
    auto* Instance = Read(Graph, ActiveInstance);
    auto* Owned = Branch(Graph, Pin(Entry, TEXT("then")), Valid(Graph, Instance));
    Wire(Pin(Owned, TEXT("else")), Absent, TEXT("execute"));

    auto* StandardMacros = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
    check(StandardMacros);
    auto** Member = StandardMacros->MacroGraphs.FindByPredicate([](const UEdGraph* Candidate) {
        return Candidate && Candidate->GetFName() == TEXT("ForEachLoop");
    });
    check(Member);
    auto* Each = Node<UK2Node_MacroInstance>(Graph);
    Each->SetMacroGraph(*Member);
    Each->AllocateDefaultPins();
    auto* Effects = Component(Graph, ClockOwner(Graph), UStatusEffectsComponent::StaticClass());
    Wire(Pin(Owned, TEXT("then")), Each, TEXT("Exec"));
    Wire(Read(Graph, TEXT("ActiveStatusEffects"), UStatusEffectsComponent::StaticClass(), Effects), Each, TEXT("Array"));
    Wire(Pin(Each, TEXT("Completed")), Absent, TEXT("execute"));

    auto* Bank = Node<UK2Node_BreakStruct>(Graph);
    Bank->StructType = FActiveStatusEffectBank::StaticStruct();
    Bank->AllocateDefaultPins();
    Wire(Pin(Each, TEXT("Array Element")), Bank, TEXT("ActiveStatusEffectBank"));
    auto* Key = Pin(Bank, TEXT("Key"));
    auto* KeyMatches = ClockMath(Graph, TEXT("EqualEqual_ObjectObject"), Key, Read(Graph, BankKey));
    auto* KeyClass = Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetObjectClass"));
    Wire(Key, KeyClass, TEXT("Object"));
    auto* InstanceClass = Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetObjectClass"));
    Wire(Instance, InstanceClass, TEXT("Object"));
    auto* SameClass = ClockMath(Graph, TEXT("EqualEqual_ClassClass"), Pin(KeyClass, TEXT("ReturnValue")), Pin(InstanceClass, TEXT("ReturnValue")));
    auto* CanCapture = ClockMath(Graph, TEXT("BooleanAND"), Capture, SameClass);
    auto* Matches = ClockMath(Graph, TEXT("BooleanOR"), KeyMatches, CanCapture);

    // Native removal can keep the bank record while emptying its applications.
    auto* Length = Node<UK2Node_CallArrayFunction>(Graph);
    Length->SetFromFunction(UKismetArrayLibrary::StaticClass()->FindFunctionByName(TEXT("Array_Length")));
    Length->AllocateDefaultPins();
    Wire(Pin(Bank, TEXT("Effects")), Length, TEXT("TargetArray"));
    auto* HasApplications = Math(Graph, TEXT("Greater_IntInt"), Pin(Length, TEXT("ReturnValue")), TEXT("0"));
    auto* Active = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("BooleanAND"));
    Wire(Matches, Active, TEXT("A"));
    Wire(HasApplications, Active, TEXT("B"));
    auto* Found = Branch(Graph, Pin(Each, TEXT("LoopBody")), Pin(Active, TEXT("ReturnValue")));
    auto* Keep = Assign(Graph, Pin(Found, TEXT("then")), BankKey, Key);
    Wire(Pin(Keep, TEXT("then")), Present, TEXT("execute"));
}

// Refresh before the stock timeout; the absolute deadline also handles late or coalesced callbacks.
void MakeIntervalFunction(UBlueprint* Clock)
{
    auto* Entry = Function(Clock, TimerFunction);
    auto* Graph = Entry->GetGraph();
    auto* Remaining = ClockMath(Graph, TEXT("Subtract_FloatFloat"), Read(Graph, Deadline), ClockTime(Graph));
    auto* TimeLeft = Branch(Graph, Pin(Entry, TEXT("then")), Math(Graph, TEXT("Greater_FloatFloat"), Remaining, TEXT("0.0")));
    auto* Check = CheckBank(Graph, Pin(TimeLeft, TEXT("then")), false);
    auto* Alive = Branch(Graph, Pin(Check, TEXT("then")), Pin(Check, TEXT("ReturnValue")));

    // At the final transition align the native duration to the deadline, then leave later stock grants alone.
    auto* Multiple = Branch(Graph, Pin(Alive, TEXT("then")), Math(Graph, TEXT("Greater_IntInt"), Read(Graph, ChargeCount), TEXT("1")));
    auto* Refresh = PushFor(Graph, Pin(Multiple, TEXT("then")), Read(Graph, ActiveInstance), Remaining);
    auto* Accepted = Branch(Graph, Pin(Refresh, TEXT("then")), Pin(Refresh, TEXT("ReturnValue")));
    // The world float and timer manager double can disagree by sub-milliseconds at an exact layer boundary.
    auto* ForDisplay = Math(Graph, TEXT("Subtract_FloatFloat"), Remaining, TEXT("0.001"));
    auto* Quotient = ClockMath(Graph, TEXT("Divide_FloatFloat"), ForDisplay, Read(Graph, Interval));
    auto* Ceiling = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("FCeil"));
    Wire(Quotient, Ceiling, TEXT("A"));
    auto* Updated = Assign(Graph, Pin(Accepted, TEXT("then")), ChargeCount, Math(Graph, TEXT("Max"), Pin(Ceiling, TEXT("ReturnValue")), TEXT("1")));
    UpdateHudTransport(Graph, Pin(Updated, TEXT("then")), Clock->SkeletonGeneratedClass);

    // An expired or explicitly removed grant must not spend pending layers or remove anyone else's newer effect.
    auto* Clear = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("K2_ClearTimer"), Pin(TimeLeft, TEXT("else")));
    Wire(Pin(Alive, TEXT("else")), Clear, TEXT("execute"));
    Wire(Pin(Accepted, TEXT("else")), Clear, TEXT("execute"));
    Wire(Self(Graph), Clear, TEXT("Object"));
    Pin(Clear, TEXT("FunctionName"))->DefaultValue = TimerFunction;
    auto* Reset = Assign(Graph, Pin(Clear, TEXT("then")), ChargeCount);
    Pin(Reset, ChargeCount)->DefaultValue = TEXT("0");
    auto* Forget = Assign(Graph, Pin(Reset, TEXT("then")), ActiveInstance);
    auto* ForgetKey = Assign(Graph, Pin(Forget, TEXT("then")), BankKey);
    UpdateHudTransport(Graph, Pin(ForgetKey, TEXT("then")), Clock->SkeletonGeneratedClass);
}

// Extend the same native gameplay effect by precisely one stock interval per successful pickup.
void MakeChargeFunction(UBlueprint* Clock)
{
    auto* Entry = Function(Clock, ChargeFunction);
    auto* Graph = Entry->GetGraph();
    auto* Effect = Entry->CreateUserDefinedPin(TEXT("StatusEffect"), Type(UEdGraphSchema_K2::PC_Class, UStatusEffect::StaticClass()), EGPD_Output);
    auto* Fail = BoolResult(Entry, false);
    auto* Success = BoolResult(Entry, true, Fail);
    auto* Check = CheckBank(Graph, Pin(Entry, TEXT("then")), false);
    auto* Future = ClockMath(Graph, TEXT("Greater_FloatFloat"), Read(Graph, Deadline), ClockTime(Graph));
    auto* Running = Branch(Graph, Pin(Check, TEXT("then")), ClockMath(Graph, TEXT("BooleanAND"), Pin(Check, TEXT("ReturnValue")), Future));

    // Save the new deadline only when native reapplication succeeds. Each pickup adds to the prior deadline.
    auto* Room = Branch(Graph, Pin(Running, TEXT("then")), Math(Graph, TEXT("Less_IntInt"), Read(Graph, ChargeCount), TEXT("2147483647")));
    Wire(Pin(Room, TEXT("else")), Success, TEXT("execute"));
    auto* Extended = ClockMath(Graph, TEXT("Add_FloatFloat"), Read(Graph, Deadline), Read(Graph, Interval));
    auto* Until = ClockMath(Graph, TEXT("Subtract_FloatFloat"), Extended, ClockTime(Graph));
    auto* Refresh = PushFor(Graph, Pin(Room, TEXT("then")), Read(Graph, ActiveInstance), Until);
    auto* Added = Branch(Graph, Pin(Refresh, TEXT("then")), Pin(Refresh, TEXT("ReturnValue")));
    Wire(Pin(Added, TEXT("else")), Fail, TEXT("execute"));
    auto* KeepEnd = Assign(Graph, Pin(Added, TEXT("then")), Deadline, Extended);
    auto* Increase = Assign(Graph, Pin(KeepEnd, TEXT("then")), ChargeCount, Math(Graph, TEXT("Add_IntInt"), Read(Graph, ChargeCount), TEXT("1")));
    Wire(UpdateHudTransport(Graph, Pin(Increase, TEXT("then")), Clock->SkeletonGeneratedClass), Success, TEXT("execute"));

    auto* Owner = ClockOwner(Graph);
    auto* Duration = Call(Graph, UStatusEffect::StaticClass(), TEXT("GetStatusEffectDuration"));
    Wire(Effect, Duration, TEXT("StatusEffect"));
    auto* Base = Pin(Duration, TEXT("ReturnValue"));
    auto* UseTimer = Branch(Graph, Pin(Running, TEXT("else")), Math(Graph, TEXT("Greater_FloatFloat"), Base, TEXT("0.0")));
    Wire(Pin(UseTimer, TEXT("else")), Fail, TEXT("execute"));
    auto* Factory = Call(Graph, UStatusEffectsComponent::StaticClass(), TEXT("CreateStatusEffectInstance"), Pin(UseTimer, TEXT("then")));
    Wire(Effect, Factory, TEXT("StatusEffect"));
    Wire(Owner, Factory, TEXT("Owner"));
    auto* Instance = Pin(Factory, TEXT("ReturnValue"));
    auto* Created = Branch(Graph, Pin(Factory, TEXT("then")), Valid(Graph, Instance));
    Wire(Pin(Created, TEXT("else")), Fail, TEXT("execute"));
    auto* Push = PushFor(Graph, Pin(Created, TEXT("then")), Instance, Base);
    auto* Accepted = Branch(Graph, Pin(Push, TEXT("then")), Pin(Push, TEXT("ReturnValue")));
    Wire(Pin(Accepted, TEXT("else")), Fail, TEXT("execute"));
    auto* Keep = Assign(Graph, Pin(Accepted, TEXT("then")), ActiveInstance, Instance);
    auto* Register = CheckBank(Graph, Pin(Keep, TEXT("then")), true);
    auto* Registered = Branch(Graph, Pin(Register, TEXT("then")), Pin(Register, TEXT("ReturnValue")));
    // The game has already granted the pickup even if the native bank cannot be identified.
    Wire(Pin(Registered, TEXT("else")), Success, TEXT("execute"));
    auto* KeepBase = Assign(Graph, Pin(Registered, TEXT("then")), Interval, Base);
    auto* FirstEnd = Assign(Graph, Pin(KeepBase, TEXT("then")), Deadline, ClockMath(Graph, TEXT("Add_FloatFloat"), ClockTime(Graph), Base));
    auto* Initial = Assign(Graph, Pin(FirstEnd, TEXT("then")), ChargeCount);
    Pin(Initial, ChargeCount)->DefaultValue = TEXT("1");
    auto* Start = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("K2_SetTimer"), Pin(Initial, TEXT("then")));
    Wire(Self(Graph), Start, TEXT("Object"));
    // An intervening stock source grants a full interval, so half an interval leaves time to reassert the deadline.
    Wire(Math(Graph, TEXT("Multiply_FloatFloat"), Base, TEXT("0.5")), Start, TEXT("Time"));
    Pin(Start, TEXT("FunctionName"))->DefaultValue = TimerFunction;
    Pin(Start, TEXT("bLooping"))->DefaultValue = TEXT("true");
    Wire(UpdateHudTransport(Graph, Pin(Start, TEXT("then")), Clock->SkeletonGeneratedClass), Success, TEXT("execute"));
}

// Drop the old pawn's stock carrier on destruction or world travel.
void MakeClockEndPlay(UBlueprint* Clock)
{
    auto* Graph = FBlueprintEditorUtils::FindEventGraph(Clock);
    check(Graph);
    auto* End = Lifecycle(Graph, UActorComponent::StaticClass(), TEXT("ReceiveEndPlay"));
    auto* Reset = Assign(Graph, Pin(End, TEXT("then")), ChargeCount);
    Pin(Reset, ChargeCount)->DefaultValue = TEXT("0");
    UpdateHudTransport(Graph, Pin(Reset, TEXT("then")), Clock->SkeletonGeneratedClass);
}

// Call the matching instance function on a valid clock.
UK2Node_CallFunction* AddCharge(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Clock, UClass* Class, UEdGraphPin* Effect)
{
    auto* Grant = Call(Graph, Class, ChargeFunction, Exec);
    Wire(Clock, Grant, TEXT("self"));
    Wire(Effect, Grant, TEXT("StatusEffect"));
    return Grant;
}

// Update the canister's native tags in place so the grant state dies with it.
UEdGraphPin* ChangePickupTag(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Tags, UEdGraphPin* Tag, bool Add)
{
    auto* Edit = Node<UK2Node_CallArrayFunction>(Graph);
    Edit->SetFromFunction(UKismetArrayLibrary::StaticClass()->FindFunctionByName(Add ? TEXT("Array_AddUnique") : TEXT("Array_RemoveItem")));
    Edit->AllocateDefaultPins();
    Wire(Exec, Edit, TEXT("execute"));
    Wire(Tags, Edit, TEXT("TargetArray"));
    Wire(Tag, Edit, Add ? TEXT("NewItem") : TEXT("Item"));
    return Pin(Edit, TEXT("then"));
}

// Provide the canister's expected signature and route only host-authoritative applications.
void MakeLibraryFunction(UBlueprint* Library, UClass* ClockClass)
{
    auto* Entry = Function(Library, GrantFunction);
    // A normal Blueprint function avoids the automatic extra WorldContext argument of Blueprint libraries.
    Entry->AddExtraFlags(FUNC_Static | FUNC_BlueprintAuthorityOnly);
    auto* Graph = Entry->GetGraph();
    auto* Effect = Entry->CreateUserDefinedPin(TEXT("StatusEffect"), Type(UEdGraphSchema_K2::PC_Class, UStatusEffect::StaticClass()), EGPD_Output);
    auto* Target = Entry->CreateUserDefinedPin(TEXT("Target"), Type(UEdGraphSchema_K2::PC_Object, AActor::StaticClass()), EGPD_Output);
    auto* Source = Entry->CreateUserDefinedPin(TEXT("Owner"), Type(UEdGraphSchema_K2::PC_Object, AActor::StaticClass()), EGPD_Output);
    auto* Reject = BoolResult(Entry, false);
    auto* Accept = BoolResult(Entry, true, Reject);
    auto* Server = Call(Graph, AActor::StaticClass(), TEXT("HasAuthority"));
    Wire(Target, Server, TEXT("self"));
    auto* IsServer = Branch(Graph, Pin(Entry, TEXT("then")), Pin(Server, TEXT("ReturnValue")));
    Wire(Pin(IsServer, TEXT("else")), Reject, TEXT("execute"));

    // The stock trigger can fire again before a hidden canister expires. Claim before any effect callbacks.
    auto* HasSource = Branch(Graph, Pin(IsServer, TEXT("then")), Valid(Graph, Source));
    auto* TargetPath = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("GetPathName"));
    Wire(Target, TargetPath, TEXT("Object"));
    auto* TagText = Call(Graph, UKismetStringLibrary::StaticClass(), TEXT("Concat_StrStr"));
    Pin(TagText, TEXT("A"))->DefaultValue = PickupTagPrefix;
    Wire(Pin(TargetPath, TEXT("ReturnValue")), TagText, TEXT("B"));
    auto* TagName = Call(Graph, UKismetStringLibrary::StaticClass(), TEXT("Conv_StringToName"));
    Wire(Pin(TagText, TEXT("ReturnValue")), TagName, TEXT("InString"));
    auto* Tag = Pin(TagName, TEXT("ReturnValue"));
    auto* Tags = Read(Graph, TEXT("Tags"), AActor::StaticClass(), Source);
    auto* HasTag = Call(Graph, AActor::StaticClass(), TEXT("ActorHasTag"));
    Wire(Source, HasTag, TEXT("self"));
    Wire(Tag, HasTag, TEXT("Tag"));
    auto* Duplicate = Branch(Graph, Pin(HasSource, TEXT("then")), Pin(HasTag, TEXT("ReturnValue")));
    Wire(Pin(Duplicate, TEXT("then")), Reject, TEXT("execute"));
    auto* Claimed = ChangePickupTag(Graph, Pin(Duplicate, TEXT("else")), Tags, Tag, true);

    auto* ExistingClock = Component(Graph, Target, ClockClass);
    auto* Exists = Branch(Graph, Claimed, Valid(Graph, ExistingClock));
    Wire(Pin(HasSource, TEXT("else")), Exists, TEXT("execute"));
    auto* Current = AddCharge(Graph, Pin(Exists, TEXT("then")), ExistingClock, ClockClass, Effect);
    auto* Applied = Branch(Graph, Pin(Current, TEXT("then")), Pin(Current, TEXT("ReturnValue")));

    auto* Attach = Call(Graph, AActor::StaticClass(), TEXT("AddComponentByClass"), Pin(Exists, TEXT("else")));
    Pin(Attach, TEXT("Class"))->DefaultObject = ClockClass;
    Pin(Attach, TEXT("bManualAttachment"))->DefaultValue = TEXT("true");
    Pin(Attach, TEXT("bDeferredFinish"))->DefaultValue = TEXT("false");
    auto* Identity = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeTransform"));
    Wire(Pin(Identity, TEXT("ReturnValue")), Attach, TEXT("RelativeTransform"));
    Wire(Target, Attach, TEXT("self"));
    auto* Clock = CastTo(Graph, Pin(Attach, TEXT("ReturnValue")), ClockClass);
    auto* Attached = Branch(Graph, Pin(Attach, TEXT("then")), Valid(Graph, Clock));
    auto* New = AddCharge(Graph, Pin(Attached, TEXT("then")), Clock, ClockClass, Effect);
    auto* Started = Branch(Graph, Pin(New, TEXT("then")), Pin(New, TEXT("ReturnValue")));
    Wire(Pin(Applied, TEXT("then")), Accept, TEXT("execute"));
    Wire(Pin(Started, TEXT("then")), Accept, TEXT("execute"));

    auto* Fallback = Call(Graph, UStatusEffectsComponent::StaticClass(), GrantFunction, Pin(Applied, TEXT("else")));
    Wire(Pin(Attached, TEXT("else")), Fallback, TEXT("execute"));
    Wire(Pin(Started, TEXT("else")), Fallback, TEXT("execute"));
    Wire(Effect, Fallback, TEXT("StatusEffect"));
    Wire(Target, Fallback, TEXT("Target"));
    Wire(Source, Fallback, TEXT("Owner"));

    // Leave a successful native grant claimed. Release it only if both grant paths failed.
    auto* Granted = Branch(Graph, Pin(Fallback, TEXT("then")), Pin(Fallback, TEXT("ReturnValue")));
    Wire(Pin(Granted, TEXT("then")), Accept, TEXT("execute"));
    auto* CanRelease = Branch(Graph, Pin(Granted, TEXT("else")), Valid(Graph, Source));
    Wire(ChangePickupTag(Graph, Pin(CanRelease, TEXT("then")), Tags, Tag, false), Reject, TEXT("execute"));
    Wire(Pin(CanRelease, TEXT("else")), Reject, TEXT("execute"));
}

// Create a Blueprint under the mod's private content mount.
UBlueprint* Blueprint(UClass* Parent, const TCHAR* Name)
{
    return FKismetEditorUtilities::CreateBlueprint(Parent, CreatePackage(*(FString(Mount) + Name)), FName(Name),
        BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
}

// Compile and save a generated asset using normal editor serialization.
bool Save(UBlueprint* Asset)
{
    FCompilerResultsLog Results;
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Asset);
    FKismetEditorUtilities::CompileBlueprint(Asset, EBlueprintCompileOptions::None, &Results);
    if (Results.NumErrors || Asset->Status == BS_Error) { return false; }
    auto* Package = Asset->GetOutermost();
    const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
    return UPackage::SavePackage(Package, Asset, RF_Public | RF_Standalone, *File, GError);
}

#include "OverchargeStackHud.inl"
}

// Generate and validate the gameplay assets and opt-in HUD.
int32 UOverchargeStackAuthorCommandlet::Main(const FString&)
{
    auto* Clock = Blueprint(UActorComponent::StaticClass(), ClockName);
    check(FBlueprintEditorUtils::AddMemberVariable(Clock, FName(ChargeCount), Type(UEdGraphSchema_K2::PC_Int)));
    check(FBlueprintEditorUtils::AddMemberVariable(Clock, FName(ActiveInstance), Type(UEdGraphSchema_K2::PC_Object, UStatusEffect::StaticClass())));
    check(FBlueprintEditorUtils::AddMemberVariable(Clock, FName(BankKey), Type(UEdGraphSchema_K2::PC_Object, UStatusEffect::StaticClass())));
    check(FBlueprintEditorUtils::AddMemberVariable(Clock, FName(Deadline), Type(UEdGraphSchema_K2::PC_Float)));
    check(FBlueprintEditorUtils::AddMemberVariable(Clock, FName(Interval), Type(UEdGraphSchema_K2::PC_Float)));
    AddHudTransportState(Clock);
    MakeHudTransportFunction(Clock);
    MakeActiveFunction(Clock);
    if (!Save(Clock)) { return 1; }
    MakeIntervalFunction(Clock);
    MakeChargeFunction(Clock);
    MakeClockEndPlay(Clock);
    if (!Save(Clock)) { return 1; }
    check(!CastChecked<UActorComponent>(Clock->GeneratedClass->GetDefaultObject())->GetIsReplicated());

    auto* Library = Blueprint(UObject::StaticClass(), LibraryName);
    MakeLibraryFunction(Library, Clock->GeneratedClass);
    if (!Save(Library)) { return 1; }
    const auto* Grant = Library->GeneratedClass->FindFunctionByName(FName(GrantFunction));
    check(Grant && Grant->HasAnyFunctionFlags(FUNC_Static) && Grant->NumParms == 4);
    if (!MakeLocalHud()) { return 1; }
    UE_LOG(LogTemp, Display, TEXT("OVERCHARGE_STACK_GENERATED"));
    return 0;
}
