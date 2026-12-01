// Adapt the local badge to Status Effect Duration Indicator 1.7 without changing its widget tree.

// SEDI's published widget interface and the two owned optional-compatibility assets.
constexpr TCHAR SediRowPackage[] = TEXT("/Game/ModContentSEDI/Widgets/WBP_StatusItem");
constexpr TCHAR SediAnchorField[] = TEXT("IconBarPretty");
constexpr TCHAR SediResolverName[] = TEXT("BP_SediBadgeResolver");
constexpr TCHAR SediInterfaceName[] = TEXT("BPI_SediBadgeResolver");
constexpr TCHAR SediFindFunction[] = TEXT("FindSediIcon");
// Keep the resolver local and probe for the optional package only after its widget has been loaded.
constexpr TCHAR SediResolverRef[] = TEXT("SediBadgeResolver");
constexpr TCHAR SediLoadAttempted[] = TEXT("SediLoadAttempted");
// Draw the independent badge above the HUD panel that owns the anchor.
constexpr TCHAR SediBadgeZOrder[] = TEXT("20");

// Declare the small interface used before the optional resolver class is loaded.
UBlueprint* MakeSediResolverInterface()
{
    const auto Path = FString(Mount) + SediInterfaceName;
    auto* Interface = FKismetEditorUtilities::CreateBlueprint(UInterface::StaticClass(), CreatePackage(*Path),
        FName(SediInterfaceName), BPTYPE_Interface, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
    auto* Entry = Function(Interface, SediFindFunction);
    Entry->CreateUserDefinedPin(TEXT("Controller"), Type(UEdGraphSchema_K2::PC_Object, APlayerController::StaticClass()), EGPD_Output);
    Entry->CreateUserDefinedPin(TEXT("Affliction"), Type(UEdGraphSchema_K2::PC_Object, UPawnAffliction::StaticClass()), EGPD_Output);
    auto* Result = FBlueprintEditorUtils::FindOrCreateFunctionResultNode(Entry);
    Result->CreateUserDefinedPin(TEXT("ReturnValue"), Type(UEdGraphSchema_K2::PC_Object, UWidget::StaticClass()), EGPD_Input);
    if (Pin(Result, TEXT("execute"))->LinkedTo.Num() == 0) { Wire(Pin(Entry, TEXT("then")), Result, TEXT("execute")); }
    return Save(Interface) ? Interface : nullptr;
}

// The editor needs only the foreign field signatures. This stand-in never enters the player Pak.
UWidgetBlueprint* MakeSediRowFixture()
{
    auto* Row = NewWidgetBlueprint(SediRowPackage);
    check(FBlueprintEditorUtils::AddMemberVariable(Row, TEXT("Affliction"), Type(UEdGraphSchema_K2::PC_Object, UPawnAffliction::StaticClass())));
    check(FBlueprintEditorUtils::AddMemberVariable(Row, SediAnchorField, Type(UEdGraphSchema_K2::PC_Object, UProgressBar::StaticClass())));
    return Save(Row) ? Row : nullptr;
}

// Resolve an exact visible SEDI icon for the local player and ignore other status rows.
bool MakeSediResolver(UClass* HudClass, UClass* Interface)
{
    auto* Row = MakeSediRowFixture();
    if (!Row) { return false; }
    auto* Resolver = Blueprint(UActorComponent::StaticClass(), SediResolverName);
    // Register the completed interface graph at save time so the editor never compiles an empty stub.
    auto* Graph = FBlueprintEditorUtils::CreateNewGraph(Resolver, SediFindFunction, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
    FBlueprintEditorUtils::CreateFunctionGraph(Resolver, Graph, false, Interface);
    auto& Description = Resolver->ImplementedInterfaces.AddDefaulted_GetRef();
    Description.Interface = Interface;
    Description.Graphs.Add(Graph);
    TArray<UK2Node_FunctionEntry*> Entries;
    Graph->GetNodesOfClass(Entries);
    check(Entries.Num() == 1);
    auto* Entry = Entries[0];
    auto* Absent = FBlueprintEditorUtils::FindOrCreateFunctionResultNode(Entry);
    Pin(Absent, TEXT("execute"))->BreakAllPinLinks();
    auto* Found = Node<UK2Node_FunctionResult>(Graph);
    Found->FunctionReference = Absent->FunctionReference;
    Found->AllocateDefaultPins();
    auto* Hud = CastTo(Graph, ClockOwner(Graph), HudClass);
    auto* HaveHud = Branch(Graph, Pin(Entry, TEXT("then")), Valid(Graph, Hud));
    Wire(Pin(HaveHud, TEXT("else")), Absent, TEXT("execute"));
    auto* Each = FindHudRows(Graph, Pin(HaveHud, TEXT("then")), Row->GeneratedClass);
    Wire(Pin(Each, TEXT("Completed")), Absent, TEXT("execute"));
    auto* Item = CastTo(Graph, Pin(Each, TEXT("Array Element")), Row->GeneratedClass);
    auto* Match = Branch(Graph, Pin(Each, TEXT("LoopBody")), HudBinary(Graph, TEXT("EqualEqual_ObjectObject"),
        Read(Graph, TEXT("Affliction"), Row->GeneratedClass, Item), Pin(Entry, TEXT("Affliction"))));
    auto* Local = Branch(Graph, Pin(Match, TEXT("then")), MatchesHudOwner(Graph, Item, Pin(Entry, TEXT("Controller"))));
    auto* Icon = Read(Graph, SediAnchorField, Row->GeneratedClass, Item);
    auto* HasIcon = Branch(Graph, Pin(Local, TEXT("then")), Valid(Graph, Icon));
    auto* Inspect = InspectHudAnchor(Graph, Pin(HasIcon, TEXT("then")), Icon, HudClass, Hud);
    auto* Visible = Branch(Graph, Pin(Inspect, TEXT("then")), Pin(Inspect, TEXT("ReturnValue")));
    auto* Geometry = HudGet(Graph, UWidget::StaticClass(), TEXT("GetCachedGeometry"), Icon);
    auto* Size = Call(Graph, USlateBlueprintLibrary::StaticClass(), TEXT("GetLocalSize"));
    Wire(Geometry, Size, TEXT("Geometry"));
    auto* Axes = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("BreakVector2D"));
    Wire(Pin(Size, TEXT("ReturnValue")), Axes, TEXT("InVec"));
    auto* LaidOut = Branch(Graph, Pin(Visible, TEXT("then")), HudBinary(Graph, TEXT("BooleanAND"),
        Math(Graph, TEXT("Greater_FloatFloat"), Pin(Axes, TEXT("X")), TEXT("0.0")),
        Math(Graph, TEXT("Greater_FloatFloat"), Pin(Axes, TEXT("Y")), TEXT("0.0"))));
    Wire(Pin(LaidOut, TEXT("then")), Found, TEXT("execute"));
    Wire(Icon, Found, TEXT("ReturnValue"));
    return Save(Resolver);
}

// Build soft references from paths so the base HUD has no linker dependency on SEDI.
UEdGraphPin* HudSoftClass(UEdGraph* Graph, const FString& Path)
{
    auto* Make = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("MakeSoftClassPath"));
    Pin(Make, TEXT("PathString"))->DefaultValue = Path;
    auto* Convert = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("Conv_SoftClassPathToSoftClassRef"));
    Wire(Pin(Make, TEXT("ReturnValue")), Convert, TEXT("SoftClassPath"));
    return Pin(Convert, TEXT("ReturnValue"));
}

// Position the existing badge in our own viewport layer, leaving the SEDI layout untouched.
void AttachSediBadge(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Controller, UEdGraphPin* Icon,
    UEdGraphPin* Count, UClass* BadgeClass, UK2Node_FunctionResult* Exit)
{
    auto* Badge = Read(Graph, BadgeRef);
    auto* Mounted = Branch(Graph, Exec, HudGet(Graph, UUserWidget::StaticClass(), TEXT("IsInViewport"), Badge));
    Pin(Mounted, TEXT("execute"))->BreakAllPinLinks();
    EnsureBadge(Graph, Exec, Controller, BadgeClass, Mounted);
    auto* Detach = Call(Graph, UWidget::StaticClass(), TEXT("RemoveFromParent"), Pin(Mounted, TEXT("else")));
    Wire(Badge, Detach, TEXT("self"));
    auto* Align = Call(Graph, UUserWidget::StaticClass(), TEXT("SetAlignmentInViewport"), Pin(Detach, TEXT("then")));
    Wire(Badge, Align, TEXT("self"));
    Pin(Align, TEXT("Alignment"))->DefaultValue = TEXT("(X=1.0,Y=1.0)");
    auto* Add = Call(Graph, UUserWidget::StaticClass(), TEXT("AddToViewport"), Pin(Align, TEXT("then")));
    Wire(Badge, Add, TEXT("self"));
    Pin(Add, TEXT("ZOrder"))->DefaultValue = SediBadgeZOrder;

    auto* Geometry = HudGet(Graph, UWidget::StaticClass(), TEXT("GetCachedGeometry"), Icon);
    auto* Size = Call(Graph, USlateBlueprintLibrary::StaticClass(), TEXT("GetLocalSize"));
    Wire(Geometry, Size, TEXT("Geometry"));
    auto* ToViewport = Call(Graph, USlateBlueprintLibrary::StaticClass(), TEXT("LocalToViewport"));
    UseWorldContext(Graph, ToViewport);
    Wire(Geometry, ToViewport, TEXT("Geometry"));
    Wire(Pin(Size, TEXT("ReturnValue")), ToViewport, TEXT("LocalCoordinate"));
    auto* Position = Call(Graph, UUserWidget::StaticClass(), TEXT("SetPositionInViewport"), Pin(Add, TEXT("then")));
    Wire(Pin(Mounted, TEXT("then")), Position, TEXT("execute"));
    Wire(Badge, Position, TEXT("self"));
    Wire(Pin(ToViewport, TEXT("PixelPosition")), Position, TEXT("Position"));
    FinishBadge(Graph, Pin(Position, TEXT("then")), Count, BadgeClass, Exit);
}

// Keep the optional component on the existing local InitCave actor.
void AddSediBadgeState(UBlueprint* Init)
{
    check(FBlueprintEditorUtils::AddMemberVariable(Init, SediResolverRef, Type(UEdGraphSchema_K2::PC_Object, UActorComponent::StaticClass())));
    check(FBlueprintEditorUtils::AddMemberVariable(Init, SediLoadAttempted, Type(UEdGraphSchema_K2::PC_Boolean)));
}

// Ask the optional resolver only when the stock anchor is unavailable.
void TrySediBadge(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Controller, UEdGraphPin* Count,
    UClass* BadgeClass, UPawnAffliction* Affliction, UClass* Interface, UK2Node_FunctionResult* Exit, UEdGraphNode* Hide)
{
    auto* Resolver = Read(Graph, SediResolverRef);
    auto* Ready = Branch(Graph, Exec, Valid(Graph, Resolver));
    auto* Tried = Branch(Graph, Pin(Ready, TEXT("else")), Read(Graph, SediLoadAttempted));
    Wire(Pin(Tried, TEXT("then")), Hide, TEXT("execute"));
    const auto RowClassPath = FString(SediRowPackage) + TEXT(".WBP_StatusItem_C");
    auto* LoadedRow = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("Conv_SoftClassReferenceToClass"));
    Wire(HudSoftClass(Graph, RowClassPath), LoadedRow, TEXT("SoftClass"));
    auto* ValidRow = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("IsValidClass"));
    Wire(Pin(LoadedRow, TEXT("ReturnValue")), ValidRow, TEXT("Class"));
    auto* Available = Branch(Graph, Pin(Tried, TEXT("else")), Pin(ValidRow, TEXT("ReturnValue")));
    Wire(Pin(Available, TEXT("else")), Hide, TEXT("execute"));
    auto* Attempt = Assign(Graph, Pin(Available, TEXT("then")), SediLoadAttempted);
    Pin(Attempt, SediLoadAttempted)->DefaultValue = TEXT("true");
    auto* Load = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("LoadClassAsset_Blocking"), Pin(Attempt, TEXT("then")));
    const auto ResolverPath = FString::Printf(TEXT("%s%s.%s_C"), Mount, SediResolverName, SediResolverName);
    Wire(HudSoftClass(Graph, ResolverPath), Load, TEXT("AssetClass"));
    auto* ComponentClass = Node<UK2Node_ClassDynamicCast>(Graph);
    ComponentClass->TargetType = UActorComponent::StaticClass();
    ComponentClass->SetPurity(true);
    ComponentClass->AllocateDefaultPins();
    Wire(Pin(Load, TEXT("ReturnValue")), ComponentClass->GetCastSourcePin());
    auto* Loaded = Branch(Graph, Pin(Load, TEXT("then")), ComponentClass->GetBoolSuccessPin());
    Wire(Pin(Loaded, TEXT("else")), Hide, TEXT("execute"));
    auto* Add = Call(Graph, AActor::StaticClass(), TEXT("AddComponentByClass"), Pin(Loaded, TEXT("then")));
    Wire(ComponentClass->GetCastResultPin(), Add, TEXT("Class"));
    Wire(Self(Graph), Add, TEXT("self"));
    Pin(Add, TEXT("bManualAttachment"))->DefaultValue = TEXT("true");
    Pin(Add, TEXT("bDeferredFinish"))->DefaultValue = TEXT("false");
    auto* Identity = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeTransform"));
    Wire(Pin(Identity, TEXT("ReturnValue")), Add, TEXT("RelativeTransform"));
    auto* Store = Assign(Graph, Pin(Add, TEXT("then")), SediResolverRef, Pin(Add, TEXT("ReturnValue")));

    auto* Find = Node<UK2Node_Message>(Graph);
    Find->FunctionReference.SetExternalMember(SediFindFunction, Interface);
    Find->AllocateDefaultPins();
    Wire(Pin(Ready, TEXT("then")), Find, TEXT("execute"));
    Wire(Pin(Store, TEXT("then")), Find, TEXT("execute"));
    Wire(Resolver, Find, TEXT("self"));
    Wire(Controller, Find, TEXT("Controller"));
    Pin(Find, TEXT("Affliction"))->DefaultObject = Affliction;
    auto* Icon = Pin(Find, TEXT("ReturnValue"));
    auto* Found = Branch(Graph, Pin(Find, TEXT("then")), Valid(Graph, Icon));
    Wire(Pin(Found, TEXT("else")), Hide, TEXT("execute"));
    AttachSediBadge(Graph, Pin(Found, TEXT("then")), Controller, Icon, Count, BadgeClass, Exit);
}
