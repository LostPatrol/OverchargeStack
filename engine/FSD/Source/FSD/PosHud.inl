// Build the local badge and follow the active stock or SEDI overcharge icon.

// Stock references are authored as editor fixtures and resolved from the game at runtime.
constexpr TCHAR StockItemPackage[] = TEXT("/Game/UI/MainOnscreenHUD/HUD_DamageClass_Item");
constexpr TCHAR StockAfflictionPackage[] = TEXT("/Game/GameElements/PawnAffliction/PAF_PowerAttackFastRegen");
constexpr TCHAR StockFontPackage[] = TEXT("/Game/Art/Fonts/Carbon");
// Public local assets and the fields used by the widget graph.
constexpr TCHAR BadgeName[] = TEXT("WBP_OverchargeBadge");
constexpr TCHAR BadgeText[] = TEXT("LayerText");
constexpr TCHAR BadgeRef[] = TEXT("LayerBadge");
constexpr TCHAR BadgeCount[] = TEXT("LastLayerCount");
constexpr TCHAR BadgeFunction[] = TEXT("UpdateCount");
constexpr TCHAR HudRefresh[] = TEXT("RefreshOverchargeBadge");
// The badge must belong to a visible branch of a viewport HUD.
constexpr TCHAR HudBranchFunction[] = TEXT("IsVisibleHudBranch");
constexpr TCHAR NetworkCountFunction[] = TEXT("GetNetworkChargeCount");
// A short refresh also follows stock HUD rebuilds and animation without a per-frame search.
constexpr TCHAR HudRefreshSeconds[] = TEXT("0.2");
// Use the stock icon's 90-unit canvas scale for the compact count plate.
constexpr int32 BadgeFontSize = 22;
constexpr float BadgeMinWidth = 27.0f;

// The author and cold cooker both compile this graph. UE 4.27 reflects the root but exposes no Blueprint getter.
void ExposeHudRootForCompilation()
{
    FString Commandlet;
    if (!FParse::Value(FCommandLine::Get(), TEXT("run="), Commandlet) ||
        !(Commandlet.Equals(TEXT("PosAuthor"), ESearchCase::IgnoreCase) || Commandlet.Equals(TEXT("Cook"), ESearchCase::IgnoreCase))) { return; }
    auto* Root = FindFProperty<FObjectPropertyBase>(UWidgetTree::StaticClass(), TEXT("RootWidget"));
    check(Root);
    Root->SetPropertyFlags(CPF_BlueprintVisible | CPF_BlueprintReadOnly);
}

// Only editor commandlet processes need the authoring metadata. The Pak reads the game's existing field.
const FDelegateHandle HudRootCompilerSetup = FCoreDelegates::OnPostEngineInit.AddStatic(&ExposeHudRootForCompilation);

// Create a Widget Blueprint with a normal UMG tree and no custom runtime superclass.
UWidgetBlueprint* NewWidgetBlueprint(const FString& Path)
{
    return CastChecked<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(UUserWidget::StaticClass(),
        CreatePackage(*Path), FName(*FPackageName::GetShortName(Path)), BPTYPE_Normal,
        UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
}

// Persist asset references so a separate cooker process resolves them on demand.
template<class T>
T* StockAsset(const TCHAR* Path)
{
    auto* Package = CreatePackage(Path);
    auto* Asset = NewObject<T>(Package, FName(*FPackageName::GetShortName(Path)), RF_Public | RF_Standalone);
    if (auto* Font = Cast<UFont>(Asset)) { Font->FontCacheType = EFontCacheType::Runtime; }
    const auto Filename = FPackageName::LongPackageNameToFilename(Path, FPackageName::GetAssetPackageExtension());
    check(UPackage::SavePackage(Package, Asset, RF_Public | RF_Standalone, *Filename, GError));
    return Asset;
}

// Declare only the public fields read from the original HUD icon widget.
UWidgetBlueprint* MakeStockItem()
{
    auto* Item = NewWidgetBlueprint(StockItemPackage);
    Item->WidgetTree->RootWidget = Item->WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("FixtureRoot"));
    check(FBlueprintEditorUtils::AddMemberVariable(Item, TEXT("Affliction"), Type(UEdGraphSchema_K2::PC_Object, UPawnAffliction::StaticClass())));
    check(FBlueprintEditorUtils::AddMemberVariable(Item, TEXT("Icon"), Type(UEdGraphSchema_K2::PC_Object, UImage::StaticClass())));
    check(FBlueprintEditorUtils::AddMemberVariable(Item, TEXT("Activated"), Type(UEdGraphSchema_K2::PC_Boolean)));
    return Save(Item) ? Item : nullptr;
}

// Apply a matte plate color. The two nested borders give the stock HUD's inset edge.
void BadgeBorder(UBorder* Border, const TCHAR* Color, const FMargin& Padding)
{
    Border->SetBrush(FSlateColorBrush(FLinearColor::FromSRGBColor(FColor::FromHex(Color))));
    Border->SetPadding(Padding);
}

// Match the original icon's magenta tint with a subdued violet edge and a charcoal plate.
void BuildBadgeTree(UWidgetBlueprint* Badge, UFont* Font)
{
    auto* Tree = Badge->WidgetTree;
    auto* Edge = Tree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("BadgeEdge"));
    BadgeBorder(Edge, TEXT("CA8ED8EA"), FMargin(1.0f, 1.0f, 2.0f, 2.0f));
    auto* Plate = Tree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("BadgePlate"));
    BadgeBorder(Plate, TEXT("241727F7"), FMargin(4.0f, 0.0f, 3.0f, 1.0f));
    auto* Size = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("BadgeWidth"));
    Size->SetMinDesiredWidth(BadgeMinWidth);
    auto* Layer = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), BadgeText);
    Layer->bIsVariable = true;
    Layer->SetJustification(ETextJustify::Center);
    Layer->SetColorAndOpacity(FSlateColor(FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("FAF3FBFF")))));
    FSlateFontInfo Digits(Font, BadgeFontSize, TEXT("2. Bold"));
    Digits.OutlineSettings.OutlineSize = 1;
    Digits.OutlineSettings.OutlineColor = FLinearColor(0.021f, 0.013f, 0.023f, 1.0f);
    Layer->SetFont(Digits);
    Layer->SetShadowOffset(FVector2D(0.0f, 1.0f));
    Layer->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.72f));
    Size->AddChild(Layer);
    Plate->AddChild(Size);
    Edge->AddChild(Plate);
    Tree->RootWidget = Edge;
}

// Set a runtime UMG visibility enum on the entire badge.
void BadgeVisibility(UEdGraph* Graph, UEdGraphPin* Exec, const TCHAR* Visibility)
{
    auto* Set = Call(Graph, UWidget::StaticClass(), TEXT("SetVisibility"), Exec);
    Wire(Self(Graph), Set, TEXT("self"));
    Pin(Set, TEXT("InVisibility"))->DefaultValue = Visibility;
}

// Show digits only for two or more remaining intervals, with no stale displayed text at one.
void MakeBadgeFunction(UWidgetBlueprint* Badge)
{
    auto* Entry = Function(Badge, BadgeFunction);
    auto* Graph = Entry->GetGraph();
    auto* Count = Entry->CreateUserDefinedPin(TEXT("LayerCount"), Type(UEdGraphSchema_K2::PC_Int), EGPD_Output);
    auto* Many = Branch(Graph, Pin(Entry, TEXT("then")), Math(Graph, TEXT("Greater_IntInt"), Count, TEXT("1")));

    auto* Text = Call(Graph, UTextBlock::StaticClass(), TEXT("SetText"), Pin(Many, TEXT("else")));
    Wire(Read(Graph, BadgeText), Text, TEXT("self"));
    BadgeVisibility(Graph, Pin(Text, TEXT("then")), TEXT("Collapsed"));

    auto* Number = Call(Graph, UKismetTextLibrary::StaticClass(), TEXT("Conv_IntToText"));
    Wire(Count, Number, TEXT("Value"));
    Pin(Number, TEXT("bUseGrouping"))->DefaultValue = TEXT("false");
    auto* Digits = Call(Graph, UTextBlock::StaticClass(), TEXT("SetText"), Pin(Many, TEXT("then")));
    Wire(Read(Graph, BadgeText), Digits, TEXT("self"));
    Wire(Pin(Number, TEXT("ReturnValue")), Digits, TEXT("InText"));
    BadgeVisibility(Graph, Pin(Digits, TEXT("then")), TEXT("SelfHitTestInvisible"));
}

// Build the purely local widget. The tree starts collapsed until an actual multi-stack is found.
UWidgetBlueprint* MakeBadge(UFont* Font)
{
    auto* Badge = NewWidgetBlueprint(FString(Mount) + BadgeName);
    BuildBadgeTree(Badge, Font);
    FKismetEditorUtilities::CompileBlueprint(Badge);
    MakeBadgeFunction(Badge);
    if (!Save(Badge)) { return nullptr; }
    auto* Defaults = CastChecked<UUserWidget>(Badge->GeneratedClass->GetDefaultObject());
    Defaults->SetVisibility(ESlateVisibility::Collapsed);
    return Save(Badge) ? Badge : nullptr;
}

// Connect an owning-player context to a stock UMG call.
void UseWorldContext(UEdGraph* Graph, UEdGraphNode* Node)
{
    if (auto* Context = Node->FindPin(TEXT("WorldContextObject"))) { Wire(Self(Graph), Context); }
}

// Read the actual icon corner in its parent canvas's coordinates.
UEdGraphPin* IconCorner(UEdGraph* Graph, UEdGraphPin* Canvas, UEdGraphPin* Icon, UEdGraphPin*& Size)
{
    auto* IconGeometry = Call(Graph, UWidget::StaticClass(), TEXT("GetCachedGeometry"));
    Wire(Icon, IconGeometry, TEXT("self"));
    auto* CanvasGeometry = Call(Graph, UWidget::StaticClass(), TEXT("GetCachedGeometry"));
    Wire(Canvas, CanvasGeometry, TEXT("self"));
    auto* LocalSize = Call(Graph, USlateBlueprintLibrary::StaticClass(), TEXT("GetLocalSize"));
    Wire(Pin(IconGeometry, TEXT("ReturnValue")), LocalSize, TEXT("Geometry"));
    Size = Pin(LocalSize, TEXT("ReturnValue"));
    auto* Absolute = Call(Graph, USlateBlueprintLibrary::StaticClass(), TEXT("LocalToAbsolute"));
    Wire(Pin(IconGeometry, TEXT("ReturnValue")), Absolute, TEXT("Geometry"));
    Wire(Size, Absolute, TEXT("LocalCoordinate"));
    auto* Local = Call(Graph, USlateBlueprintLibrary::StaticClass(), TEXT("AbsoluteToLocal"));
    Wire(Pin(CanvasGeometry, TEXT("ReturnValue")), Local, TEXT("Geometry"));
    Wire(Pin(Absolute, TEXT("ReturnValue")), Local, TEXT("AbsoluteCoordinate"));
    return Pin(Local, TEXT("ReturnValue"));
}

// Update the badge without branching on the formatted text or recreating the widget.
UEdGraphPin* SetBadgeCount(UEdGraph* Graph, UEdGraphPin* Exec, UClass* BadgeClass, UEdGraphPin* Count)
{
    auto* Update = Call(Graph, BadgeClass, BadgeFunction, Exec);
    Wire(Read(Graph, BadgeRef), Update, TEXT("self"));
    if (Count) { Wire(Count, Update, TEXT("LayerCount")); }
    else { Pin(Update, TEXT("LayerCount"))->DefaultValue = TEXT("0"); }
    return Pin(Update, TEXT("then"));
}

// Create the local badge once and join both branches at the supplied continuation.
void EnsureBadge(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Controller, UClass* BadgeClass,
    UEdGraphNode* Next)
{
    auto* Exists = Branch(Graph, Exec, Valid(Graph, Read(Graph, BadgeRef)));
    auto* Create = Call(Graph, UWidgetBlueprintLibrary::StaticClass(), TEXT("Create"), Pin(Exists, TEXT("else")));
    Pin(Create, TEXT("WidgetType"))->DefaultObject = BadgeClass;
    UseWorldContext(Graph, Create);
    Wire(Controller, Create, TEXT("OwningPlayer"));
    auto* NewBadge = CastTo(Graph, Pin(Create, TEXT("ReturnValue")), BadgeClass);
    auto* Store = Assign(Graph, Pin(Create, TEXT("then")), BadgeRef, NewBadge);
    Wire(Pin(Exists, TEXT("then")), Next, TEXT("execute"));
    Wire(Pin(Store, TEXT("then")), Next, TEXT("execute"));
}

// Update the existing plate only when its displayed value changes.
void FinishBadge(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Count, UClass* BadgeClass,
    UK2Node_FunctionResult* Exit)
{
    auto* Changed = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("NotEqual_IntInt"));
    Wire(Count, Changed, TEXT("A"));
    Wire(Read(Graph, BadgeCount), Changed, TEXT("B"));
    auto* Update = Branch(Graph, Exec, Pin(Changed, TEXT("ReturnValue")));
    auto* Remember = Assign(Graph, SetBadgeCount(Graph, Pin(Update, TEXT("then")), BadgeClass, Count), BadgeCount, Count);
    Wire(Pin(Remember, TEXT("then")), Exit, TEXT("execute"));
    Wire(Pin(Update, TEXT("else")), Exit, TEXT("execute"));
}

// Attach an existing badge to the matching stock Canvas and update its position.
void AttachBadge(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Canvas, UEdGraphPin* Corner,
    UEdGraphPin* Controller, UEdGraphPin* Count, UClass* BadgeClass, UK2Node_FunctionResult* Exit)
{

    auto* Parent = Call(Graph, UWidget::StaticClass(), TEXT("GetParent"));
    Wire(Read(Graph, BadgeRef), Parent, TEXT("self"));
    auto* Same = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("EqualEqual_ObjectObject"));
    Wire(Pin(Parent, TEXT("ReturnValue")), Same, TEXT("A"));
    Wire(Canvas, Same, TEXT("B"));
    auto* Attached = Branch(Graph, Exec, Pin(Same, TEXT("ReturnValue")));
    Pin(Attached, TEXT("execute"))->BreakAllPinLinks();
    EnsureBadge(Graph, Exec, Controller, BadgeClass, Attached);
    auto* Detach = Call(Graph, UWidget::StaticClass(), TEXT("RemoveFromParent"), Pin(Attached, TEXT("else")));
    Wire(Read(Graph, BadgeRef), Detach, TEXT("self"));
    auto* Add = Call(Graph, UCanvasPanel::StaticClass(), TEXT("AddChildToCanvas"), Pin(Detach, TEXT("then")));
    Wire(Canvas, Add, TEXT("self"));
    Wire(Read(Graph, BadgeRef), Add, TEXT("Content"));
    auto* Slot = Pin(Add, TEXT("ReturnValue"));
    auto* Size = Call(Graph, UCanvasPanelSlot::StaticClass(), TEXT("SetAutoSize"), Pin(Add, TEXT("then")));
    Wire(Slot, Size, TEXT("self"));
    Pin(Size, TEXT("InbAutoSize"))->DefaultValue = TEXT("true");
    auto* Align = Call(Graph, UCanvasPanelSlot::StaticClass(), TEXT("SetAlignment"), Pin(Size, TEXT("then")));
    Wire(Slot, Align, TEXT("self"));
    Pin(Align, TEXT("InAlignment"))->DefaultValue = TEXT("(X=1.0,Y=1.0)");
    auto* Order = Call(Graph, UCanvasPanelSlot::StaticClass(), TEXT("SetZOrder"), Pin(Align, TEXT("then")));
    Wire(Slot, Order, TEXT("self"));
    Pin(Order, TEXT("InZOrder"))->DefaultValue = TEXT("10");

    auto* CurrentSlot = Call(Graph, UWidgetLayoutLibrary::StaticClass(), TEXT("SlotAsCanvasSlot"));
    Wire(Read(Graph, BadgeRef), CurrentSlot, TEXT("Widget"));
    auto* Position = Call(Graph, UCanvasPanelSlot::StaticClass(), TEXT("SetPosition"), Pin(Order, TEXT("then")));
    Wire(Pin(Attached, TEXT("then")), Position, TEXT("execute"));
    Wire(Pin(CurrentSlot, TEXT("ReturnValue")), Position, TEXT("self"));
    Wire(Corner, Position, TEXT("InPosition"));
    FinishBadge(Graph, Pin(Position, TEXT("then")), Count, BadgeClass, Exit);
}

// Walk panel slots and nested widget-tree roots until a displayed viewport widget is reached.
void MakeHudBranchFunction(UBlueprint* Init)
{
    auto* Entry = Function(Init, HudBranchFunction);
    auto* Graph = Entry->GetGraph();
    auto WidgetType = Type(UEdGraphSchema_K2::PC_Object, UWidget::StaticClass());
    auto* Icon = Entry->CreateUserDefinedPin(TEXT("Icon"), WidgetType, EGPD_Output);
    auto* Hidden = BoolResult(Entry, false);
    auto* Visible = BoolResult(Entry, true, Hidden);
    const FName CurrentName(TEXT("CurrentWidget"));
    check(FBlueprintEditorUtils::AddLocalVariable(Init, Graph, CurrentName, WidgetType));
    const auto CurrentGuid = Entry->LocalVariables.Last().VarGuid;
    const auto AssignCurrent = [&](UEdGraphPin* Exec, UEdGraphPin* Value) {
        auto* Set = Node<UK2Node_VariableSet>(Graph);
        Set->VariableReference.SetLocalMember(CurrentName, Graph->GetName(), CurrentGuid);
        Set->AllocateDefaultPins();
        Wire(Exec, Set, TEXT("execute"));
        Wire(Value, Pin(Set, TEXT("CurrentWidget")));
        return Pin(Set, TEXT("then"));
    };
    auto* Get = Node<UK2Node_VariableGet>(Graph);
    Get->VariableReference.SetLocalMember(CurrentName, Graph->GetName(), CurrentGuid);
    Get->AllocateDefaultPins();
    auto* Current = Pin(Get, TEXT("CurrentWidget"));
    auto* Shown = Branch(Graph, AssignCurrent(Pin(Entry, TEXT("then")), Icon),
        HudGet(Graph, UWidget::StaticClass(), TEXT("IsVisible"), Current));
    Wire(Pin(Shown, TEXT("else")), Hidden, TEXT("execute"));
    auto* Parent = HudGet(Graph, UWidget::StaticClass(), TEXT("GetParent"), Current);
    auto* InPanel = Branch(Graph, Pin(Shown, TEXT("then")), Valid(Graph, Parent));
    Wire(AssignCurrent(Pin(InPanel, TEXT("then")), Parent), Shown, TEXT("execute"));

    auto* User = CastTo(Graph, Current, UUserWidget::StaticClass());
    auto* IsUser = Branch(Graph, Pin(InPanel, TEXT("else")), Valid(Graph, User));
    auto* Mounted = Branch(Graph, Pin(IsUser, TEXT("then")),
        HudGet(Graph, UUserWidget::StaticClass(), TEXT("IsInViewport"), User));
    Wire(Pin(Mounted, TEXT("then")), Visible, TEXT("execute"));

    // Only a tree's actual root can cross into the enclosing UserWidget. Detached panels retain their Outer.
    const auto OuterOf = [&](UEdGraphPin* Object) {
        auto* Outer = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("GetOuterObject"));
        Wire(Object, Outer, TEXT("Object"));
        return Pin(Outer, TEXT("ReturnValue"));
    };
    auto* Tree = CastTo(Graph, OuterOf(Current), UWidgetTree::StaticClass());
    auto* HasTree = Branch(Graph, Pin(IsUser, TEXT("else")), Valid(Graph, Tree));
    Wire(Pin(Mounted, TEXT("else")), HasTree, TEXT("execute"));
    Wire(Pin(HasTree, TEXT("else")), Hidden, TEXT("execute"));
    auto* Root = Read(Graph, TEXT("RootWidget"), UWidgetTree::StaticClass(), Tree);
    auto* AtRoot = Branch(Graph, Pin(HasTree, TEXT("then")), HudBinary(Graph, TEXT("EqualEqual_ObjectObject"), Current, Root));
    Wire(Pin(AtRoot, TEXT("else")), Hidden, TEXT("execute"));
    auto* Owner = CastTo(Graph, OuterOf(Tree), UUserWidget::StaticClass());
    auto* HasOwner = Branch(Graph, Pin(AtRoot, TEXT("then")), Valid(Graph, Owner));
    Wire(Pin(HasOwner, TEXT("else")), Hidden, TEXT("execute"));
    Wire(AssignCurrent(Pin(HasOwner, TEXT("then")), Owner), Shown, TEXT("execute"));
}

// Enumerate all local widget instances of an exact HUD row family.
UK2Node_MacroInstance* FindHudRows(UEdGraph* Graph, UEdGraphPin* Exec, UClass* ItemClass)
{
    auto* Find = Call(Graph, UWidgetBlueprintLibrary::StaticClass(), TEXT("GetAllWidgetsOfClass"), Exec);
    UseWorldContext(Graph, Find);
    Pin(Find, TEXT("WidgetClass"))->DefaultObject = ItemClass;
    Find->PinDefaultValueChanged(Pin(Find, TEXT("WidgetClass")));
    Pin(Find, TEXT("TopLevelOnly"))->DefaultValue = TEXT("false");

    auto* Standard = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
    check(Standard);
    auto** Loop = Standard->MacroGraphs.FindByPredicate([](const UEdGraph* Macro) { return Macro && Macro->GetFName() == TEXT("ForEachLoop"); });
    check(Loop);
    auto* Each = Node<UK2Node_MacroInstance>(Graph);
    Each->SetMacroGraph(*Loop);
    Each->AllocateDefaultPins();
    Wire(Pin(Find, TEXT("then")), Each, TEXT("Exec"));
    Wire(Pin(Find, TEXT("FoundWidgets")), Each, TEXT("Array"));
    return Each;
}

// Accept a local widget or a nested row for which UMG did not assign a separate owner.
UEdGraphPin* MatchesHudOwner(UEdGraph* Graph, UEdGraphPin* Item, UEdGraphPin* Controller)
{
    auto* Owner = HudGet(Graph, UUserWidget::StaticClass(), TEXT("GetOwningPlayer"), Item);
    auto* Unassigned = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("EqualEqual_ObjectObject"));
    Wire(Owner, Unassigned, TEXT("A"));
    return HudBinary(Graph, TEXT("BooleanOR"),
        HudBinary(Graph, TEXT("EqualEqual_ObjectObject"), Owner, Controller), Pin(Unassigned, TEXT("ReturnValue")));
}

// Verify that the exact icon is in the active HUD hierarchy.
UK2Node_CallFunction* InspectHudAnchor(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Icon,
    UClass* HudClass = nullptr, UEdGraphPin* Target = nullptr)
{
    auto* Inspect = Node<UK2Node_CallFunction>(Graph);
    if (HudClass) { Inspect->FunctionReference.SetExternalMember(HudBranchFunction, HudClass); }
    else { Inspect->FunctionReference.SetSelfMember(HudBranchFunction); }
    Inspect->AllocateDefaultPins();
    Wire(Exec, Inspect, TEXT("execute"));
    Wire(Icon, Inspect, TEXT("Icon"));
    if (Target) { Wire(Target, Inspect, TEXT("self")); }
    return Inspect;
}

#include "PosSediHud.inl"

// Resolve only an active instance of the precise vanilla blue-pickaxe effect icon.
UEdGraphPin* FindAfflictionIcon(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Controller,
    UEdGraphPin* Count, UClass* ItemClass, UPawnAffliction* Affliction, UClass* BadgeClass,
    UK2Node_FunctionResult* Exit)
{
    auto* Each = FindHudRows(Graph, Exec, ItemClass);

    auto* Item = CastTo(Graph, Pin(Each, TEXT("Array Element")), ItemClass);
    auto* Expected = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("EqualEqual_ObjectObject"));
    Wire(Read(Graph, TEXT("Affliction"), ItemClass, Item), Expected, TEXT("A"));
    Pin(Expected, TEXT("B"))->DefaultObject = Affliction;
    auto* Exact = Branch(Graph, Pin(Each, TEXT("LoopBody")), Pin(Expected, TEXT("ReturnValue")));
    auto* Active = Branch(Graph, Pin(Exact, TEXT("then")), Read(Graph, TEXT("Activated"), ItemClass, Item));
    auto* CanUse = Branch(Graph, Pin(Active, TEXT("then")), MatchesHudOwner(Graph, Item, Controller));
    auto* Icon = Read(Graph, TEXT("Icon"), ItemClass, Item);
    auto* HasIcon = Branch(Graph, Pin(CanUse, TEXT("then")), Valid(Graph, Icon));
    auto* Inspect = InspectHudAnchor(Graph, Pin(HasIcon, TEXT("then")), Icon);
    auto* InHud = Branch(Graph, Pin(Inspect, TEXT("then")), Pin(Inspect, TEXT("ReturnValue")));
    auto* Parent = Call(Graph, UWidget::StaticClass(), TEXT("GetParent"));
    Wire(Icon, Parent, TEXT("self"));
    auto* Canvas = CastTo(Graph, Pin(Parent, TEXT("ReturnValue")), UCanvasPanel::StaticClass());
    auto* HasCanvas = Branch(Graph, Pin(InHud, TEXT("then")), Valid(Graph, Canvas));
    UEdGraphPin* Size = nullptr;
    auto* Corner = IconCorner(Graph, Canvas, Icon, Size);
    auto* Break = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("BreakVector2D"));
    Wire(Size, Break, TEXT("InVec"));
    auto* LaidOut = Branch(Graph, Pin(HasCanvas, TEXT("then")), Math(Graph, TEXT("Greater_FloatFloat"), Pin(Break, TEXT("X")), TEXT("0.0")));
    AttachBadge(Graph, Pin(LaidOut, TEXT("then")), Canvas, Corner, Controller, Count, BadgeClass, Exit);
    return Pin(Each, TEXT("Completed"));
}

// Poll the local controller and hide the badge whenever its source or original icon disappears.
void MakeHudRefresh(UBlueprint* Init, UClass* BadgeClass, UClass* ItemClass, UPawnAffliction* Affliction, UClass* ResolverInterface)
{
    auto* Entry = Function(Init, HudRefresh);
    auto* Graph = Entry->GetGraph();
    auto* Exit = FBlueprintEditorUtils::FindOrCreateFunctionResultNode(Entry);
    Pin(Exit, TEXT("execute"))->BreakAllPinLinks();
    auto* Reset = Assign(Graph, SetBadgeCount(Graph, nullptr, BadgeClass, nullptr), BadgeCount);
    Pin(Reset, BadgeCount)->DefaultValue = TEXT("0");
    Wire(Pin(Reset, TEXT("then")), Exit, TEXT("execute"));
    auto* ResetBadgeCall = Pin(Reset, TEXT("execute"))->LinkedTo[0]->GetOwningNode();
    auto* Hide = Branch(Graph, Pin(Entry, TEXT("then")), Valid(Graph, Read(Graph, BadgeRef)));
    Pin(Hide, TEXT("execute"))->BreakAllPinLinks();
    Wire(Pin(Hide, TEXT("then")), ResetBadgeCall, TEXT("execute"));
    Wire(Pin(Hide, TEXT("else")), Exit, TEXT("execute"));

    auto* GetPc = Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetPlayerController"));
    UseWorldContext(Graph, GetPc);
    auto* Pc = Pin(GetPc, TEXT("ReturnValue"));
    auto* HasPc = Branch(Graph, Pin(Entry, TEXT("then")), Valid(Graph, Pc));
    Wire(Pin(HasPc, TEXT("else")), Hide, TEXT("execute"));
    auto* Local = Call(Graph, AController::StaticClass(), TEXT("IsLocalController"));
    Wire(Pc, Local, TEXT("self"));
    auto* IsLocal = Branch(Graph, Pin(HasPc, TEXT("then")), Pin(Local, TEXT("ReturnValue")));
    Wire(Pin(IsLocal, TEXT("else")), Hide, TEXT("execute"));

    auto* Network = Node<UK2Node_CallFunction>(Graph);
    Network->FunctionReference.SetSelfMember(FName(NetworkCountFunction));
    Network->AllocateDefaultPins();
    Wire(Pin(IsLocal, TEXT("then")), Network, TEXT("execute"));
    Wire(Pc, Network, TEXT("Controller"));
    auto* Count = Pin(Network, TEXT("ReturnValue"));
    auto* Show = Branch(Graph, Pin(Network, TEXT("then")), Math(Graph, TEXT("Greater_IntInt"), Count, TEXT("1")));
    Wire(Pin(Show, TEXT("else")), Hide, TEXT("execute"));
    auto* StockMissing = FindAfflictionIcon(Graph, Pin(Show, TEXT("then")), Pc, Count, ItemClass, Affliction, BadgeClass, Exit);
    TrySediBadge(Graph, StockMissing, Pc, Count, BadgeClass, Affliction, ResolverInterface, Exit, Hide);
}

// The regular InitCave actor runs only local UMG work and never replicates.
bool MakeLocalHud()
{
    auto* Item = MakeStockItem();
    auto* Badge = MakeBadge(StockAsset<UFont>(StockFontPackage));
    if (!Item || !Badge) { return false; }
    auto* Affliction = StockAsset<UPawnAffliction>(StockAfflictionPackage);
    auto* Init = Blueprint(AActor::StaticClass(), TEXT("InitCave"));
    auto* ResolverInterface = MakeSediResolverInterface();
    if (!ResolverInterface) { return false; }
    check(FBlueprintEditorUtils::AddMemberVariable(Init, FName(BadgeRef), Type(UEdGraphSchema_K2::PC_Object, Badge->GeneratedClass)));
    check(FBlueprintEditorUtils::AddMemberVariable(Init, FName(BadgeCount), Type(UEdGraphSchema_K2::PC_Int)));
    AddSediBadgeState(Init);
    MakeHudTransportLookup(Init);
    MakeHudBranchFunction(Init);
    FKismetEditorUtilities::CompileBlueprint(Init);
    MakeHudRefresh(Init, Badge->GeneratedClass, Item->GeneratedClass, Affliction, ResolverInterface->GeneratedClass);

    auto* Graph = FBlueprintEditorUtils::FindEventGraph(Init);
    check(Graph);
    auto* Begin = Lifecycle(Graph, AActor::StaticClass(), TEXT("ReceiveBeginPlay"));
    auto* Poll = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("K2_SetTimer"), Pin(Begin, TEXT("then")));
    Wire(Self(Graph), Poll, TEXT("Object"));
    Pin(Poll, TEXT("FunctionName"))->DefaultValue = HudRefresh;
    Pin(Poll, TEXT("Time"))->DefaultValue = HudRefreshSeconds;
    Pin(Poll, TEXT("bLooping"))->DefaultValue = TEXT("true");
    auto* End = Lifecycle(Graph, AActor::StaticClass(), TEXT("ReceiveEndPlay"));
    auto* HasBadge = Branch(Graph, Pin(End, TEXT("then")), Valid(Graph, Read(Graph, BadgeRef)));
    auto* Remove = Call(Graph, UWidget::StaticClass(), TEXT("RemoveFromParent"), Pin(HasBadge, TEXT("then")));
    Wire(Read(Graph, BadgeRef), Remove, TEXT("self"));
    return Save(Init) && MakeSediResolver(Init->GeneratedClass, ResolverInterface->GeneratedClass);
}
