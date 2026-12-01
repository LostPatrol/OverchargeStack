// Publish player-specific HUD counts through a stock marker actor and movement replication.

// Track the native marker on its authoritative overcharge component.
constexpr TCHAR HudTransportActor[] = TEXT("HudTransportActor");
constexpr TCHAR HudTransportUpdateName[] = TEXT("UpdateHudTransport");
constexpr TCHAR HudTransportLookupName[] = TEXT("GetNetworkChargeCount");

// Three exact whole-centimeter coordinates carry all 31 positive int32 bits.
constexpr const TCHAR* HudAxisNames[] = {TEXT("X"), TEXT("Y"), TEXT("Z")};
constexpr const TCHAR* HudAxisOrigins[] = {TEXT("347100"), TEXT("-234500"), TEXT("183800")};
constexpr const TCHAR* HudLimbDivisors[] = {TEXT("1"), TEXT("1024"), TEXT("1048576")};
constexpr const TCHAR* HudLimbMaxima[] = {TEXT("1023"), TEXT("1023"), TEXT("2047")};
// Right-angle yaw remains exact through the stock rotation quantizer.
constexpr TCHAR HudMarkerYaw[] = TEXT("90");

// Build a binary node with two existing values.
UEdGraphPin* HudBinary(UEdGraph* Graph, const TCHAR* Name, UEdGraphPin* Left, UEdGraphPin* Right)
{
    auto* Item = Call(Graph, UKismetMathLibrary::StaticClass(), Name);
    Wire(Left, Item, TEXT("A"));
    Wire(Right, Item, TEXT("B"));
    return Pin(Item, TEXT("ReturnValue"));
}

// Bind one reflected object getter to an explicit receiver.
UEdGraphPin* HudGet(UEdGraph* Graph, UClass* Class, const TCHAR* Name, UEdGraphPin* Target)
{
    auto* Item = Call(Graph, Class, Name);
    Wire(Target, Item, TEXT("self"));
    return Pin(Item, TEXT("ReturnValue"));
}

// Keep coordinates stable if the world rebases its local origin.
UEdGraphPin* HudRebase(UEdGraph* Graph, const TCHAR* Name, UEdGraphPin* Context, UEdGraphPin* Location)
{
    auto* Item = Call(Graph, UGameplayStatics::StaticClass(), Name);
    Wire(Context, Item, TEXT("WorldContextObject"));
    Wire(Location, Item, TEXT("WorldLocation"));
    return Pin(Item, TEXT("ReturnValue"));
}

// Encode a layer count using movement precision that vanilla clients already understand.
UEdGraphPin* HudEncode(UEdGraph* Graph, UEdGraphPin* Context, UEdGraphPin* Count)
{
    auto* Vector = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeVector"));
    for (int32 Axis = 0; Axis < UE_ARRAY_COUNT(HudAxisNames); ++Axis)
    {
        auto* Limb = Math(Graph, TEXT("Divide_IntInt"), Count, HudLimbDivisors[Axis]);
        if (Axis < 2) { Limb = Math(Graph, TEXT("Percent_IntInt"), Limb, HudLimbDivisors[1]); }
        auto* Value = Math(Graph, TEXT("Add_IntInt"), Limb, HudAxisOrigins[Axis]);
        auto* ToFloat = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("Conv_IntToFloat"));
        Wire(Value, ToFloat, TEXT("InInt"));
        Wire(Pin(ToFloat, TEXT("ReturnValue")), Vector, HudAxisNames[Axis]);
    }
    return HudRebase(Graph, TEXT("RebaseZeroOriginOntoLocal"), Context, Pin(Vector, TEXT("ReturnValue")));
}

// Add nonreplicated authoring state to the authority-only effect clock.
void AddHudTransportState(UBlueprint* Clock)
{
    check(FBlueprintEditorUtils::AddMemberVariable(Clock, FName(HudTransportActor),
        Type(UEdGraphSchema_K2::PC_Object, AActor::StaticClass())));
}

// Remove the previous marker before forgetting it or assigning a replacement.
UEdGraphPin* ClearHudTransport(UEdGraph* Graph, const TArray<UEdGraphPin*>& Entries)
{
    auto* Marker = Read(Graph, HudTransportActor);
    auto* Exists = Branch(Graph, Entries[0], Valid(Graph, Marker));
    for (int32 Index = 1; Index < Entries.Num(); ++Index)
    {
        Wire(Entries[Index], Exists, TEXT("execute"));
    }
    auto* Destroy = Call(Graph, AActor::StaticClass(), TEXT("K2_DestroyActor"), Pin(Exists, TEXT("then")));
    Wire(Marker, Destroy, TEXT("self"));
    auto* Reset = Assign(Graph, Pin(Destroy, TEXT("then")), HudTransportActor);
    Wire(Pin(Exists, TEXT("else")), Reset, TEXT("execute"));
    return Pin(Reset, TEXT("then"));
}

// Send changed coordinates without waiting for the actor's next scheduled update.
void ForceHudTransportUpdate(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Marker)
{
    auto* Update = Call(Graph, AActor::StaticClass(), TEXT("ForceNetUpdate"), Exec);
    Wire(Marker, Update, TEXT("self"));
}

// Spawn an invisible stock actor and enable its network channel after binding the recipient.
void SpawnHudTransport(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Pawn,
    UEdGraphPin* Controller, UEdGraphPin* Location)
{
    auto* Rotation = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeRotator"));
    Pin(Rotation, TEXT("Yaw"))->DefaultValue = HudMarkerYaw;
    auto* Transform = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeTransform"));
    Wire(Location, Transform, TEXT("Location"));
    Wire(Pin(Rotation, TEXT("ReturnValue")), Transform, TEXT("Rotation"));

    auto* Spawn = Call(Graph, UGameplayStatics::StaticClass(), TEXT("BeginDeferredActorSpawnFromClass"), Exec);
    Pin(Spawn, TEXT("ActorClass"))->DefaultObject = ATargetPoint::StaticClass();
    Pin(Spawn, TEXT("CollisionHandlingOverride"))->DefaultValue = TEXT("AlwaysSpawn");
    Wire(Controller, Spawn, TEXT("WorldContextObject"));
    Wire(Controller, Spawn, TEXT("Owner"));
    Wire(Pin(Transform, TEXT("ReturnValue")), Spawn, TEXT("SpawnTransform"));
    auto* Finish = Call(Graph, UGameplayStatics::StaticClass(), TEXT("FinishSpawningActor"), Pin(Spawn, TEXT("then")));
    Wire(Pin(Spawn, TEXT("ReturnValue")), Finish, TEXT("Actor"));
    Wire(Pin(Transform, TEXT("ReturnValue")), Finish, TEXT("SpawnTransform"));
    auto* Marker = Pin(Finish, TEXT("ReturnValue"));
    auto* Created = Branch(Graph, Pin(Finish, TEXT("then")), Valid(Graph, Marker));
    // PlayerController relevancy is exclusive to its connection. Instigator identifies its current pawn.
    auto* Relevancy = Assign(Graph, Pin(Created, TEXT("then")), TEXT("bNetUseOwnerRelevancy"), nullptr, AActor::StaticClass(), Marker);
    Pin(Relevancy, TEXT("bNetUseOwnerRelevancy"))->DefaultValue = TEXT("true");
    auto* Recipient = Assign(Graph, Pin(Relevancy, TEXT("then")), TEXT("Instigator"), Pawn, AActor::StaticClass(), Marker);
    auto* Remember = Assign(Graph, Pin(Recipient, TEXT("then")), HudTransportActor, Marker);
    // A listen host or solo player's marker is already visible to its local lookup.
    auto* Local = Branch(Graph, Pin(Remember, TEXT("then")),
        HudGet(Graph, AController::StaticClass(), TEXT("IsLocalController"), Controller));
    auto* Movement = Call(Graph, AActor::StaticClass(), TEXT("SetReplicateMovement"), Pin(Local, TEXT("else")));
    Wire(Marker, Movement, TEXT("self"));
    Pin(Movement, TEXT("bInReplicateMovement"))->DefaultValue = TEXT("true");
    auto* Replicate = Call(Graph, AActor::StaticClass(), TEXT("SetReplicates"), Pin(Movement, TEXT("then")));
    Wire(Marker, Replicate, TEXT("self"));
    Pin(Replicate, TEXT("bInReplicates"))->DefaultValue = TEXT("true");
    ForceHudTransportUpdate(Graph, Pin(Replicate, TEXT("then")), Marker);
}

// Track only the current recipient's marker while there are at least two layers.
void MakeHudTransportFunction(UBlueprint* Clock)
{
    auto* Entry = Function(Clock, HudTransportUpdateName);
    auto* Graph = Entry->GetGraph();
    auto* Owner = ClockOwner(Graph);
    auto* HasOwner = Branch(Graph, Pin(Entry, TEXT("then")), Valid(Graph, Owner));
    auto* Authority = Branch(Graph, Pin(HasOwner, TEXT("then")), HudGet(Graph, AActor::StaticClass(), TEXT("HasAuthority"), Owner));
    auto* Count = Read(Graph, ChargeCount);
    auto* Multiple = Branch(Graph, Pin(Authority, TEXT("then")), Math(Graph, TEXT("Greater_IntInt"), Count, TEXT("1")));
    auto* Pawn = CastTo(Graph, Owner, APawn::StaticClass());
    auto* IsPawn = Branch(Graph, Pin(Multiple, TEXT("then")), Valid(Graph, Pawn));
    auto* Controller = CastTo(Graph, HudGet(Graph, APawn::StaticClass(), TEXT("GetController"), Pawn), APlayerController::StaticClass());
    auto* HasController = Branch(Graph, Pin(IsPawn, TEXT("then")), Valid(Graph, Controller));
    ClearHudTransport(Graph, {Pin(HasOwner, TEXT("else")), Pin(Multiple, TEXT("else")),
        Pin(IsPawn, TEXT("else")), Pin(HasController, TEXT("else"))});

    auto* Marker = Read(Graph, HudTransportActor);
    auto* HaveMarker = Branch(Graph, Pin(HasController, TEXT("then")), Valid(Graph, Marker));
    auto* SameOwner = HudBinary(Graph, TEXT("EqualEqual_ObjectObject"),
        HudGet(Graph, AActor::StaticClass(), TEXT("GetOwner"), Marker), Controller);
    auto* SamePawn = HudBinary(Graph, TEXT("EqualEqual_ObjectObject"),
        Read(Graph, TEXT("Instigator"), AActor::StaticClass(), Marker), Pawn);
    auto* SameRecipient = Branch(Graph, Pin(HaveMarker, TEXT("then")), HudBinary(Graph, TEXT("BooleanAND"), SameOwner, SamePawn));
    auto* Location = HudEncode(Graph, Controller, Count);
    auto* Move = Call(Graph, AActor::StaticClass(), TEXT("K2_SetActorLocation"), Pin(SameRecipient, TEXT("then")));
    Wire(Marker, Move, TEXT("self"));
    Wire(Location, Move, TEXT("NewLocation"));
    Pin(Move, TEXT("bTeleport"))->DefaultValue = TEXT("true");
    auto* Local = Branch(Graph, Pin(Move, TEXT("then")),
        HudGet(Graph, AController::StaticClass(), TEXT("IsLocalController"), Controller));
    ForceHudTransportUpdate(Graph, Pin(Local, TEXT("else")), Marker);

    auto* Prepare = ClearHudTransport(Graph, {Pin(SameRecipient, TEXT("else")), Pin(HaveMarker, TEXT("else"))});
    SpawnHudTransport(Graph, Prepare, Pawn, Controller, Location);
}

// Update the indicator after a timer or pickup modifies the authority clock.
UEdGraphPin* UpdateHudTransport(UEdGraph* Graph, UEdGraphPin* Exec, UClass* ClockClass, UEdGraphPin* Target = nullptr)
{
    auto* Item = Call(Graph, ClockClass, HudTransportUpdateName, Exec);
    if (Target) { Wire(Target, Item, TEXT("self")); }
    return Pin(Item, TEXT("then"));
}

// Decode the marker only when all coordinate limbs and the rotation signature are valid.
UEdGraphPin* DecodeHudTransport(UEdGraph* Graph, UEdGraphPin* Context, UEdGraphPin* Marker, UEdGraphPin*& ValidMarker)
{
    auto* Rotation = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("BreakRotator"));
    Wire(HudGet(Graph, AActor::StaticClass(), TEXT("K2_GetActorRotation"), Marker), Rotation, TEXT("InRot"));
    auto* RoundYaw = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("Round"));
    Wire(Pin(Rotation, TEXT("Yaw")), RoundYaw, TEXT("A"));
    ValidMarker = Math(Graph, TEXT("EqualEqual_IntInt"), Pin(RoundYaw, TEXT("ReturnValue")), HudMarkerYaw);

    auto* Vector = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("BreakVector"));
    Wire(HudRebase(Graph, TEXT("RebaseLocalOriginOntoZero"), Context,
        HudGet(Graph, AActor::StaticClass(), TEXT("K2_GetActorLocation"), Marker)), Vector, TEXT("InVec"));
    UEdGraphPin* Result = nullptr;
    for (int32 Axis = 0; Axis < UE_ARRAY_COUNT(HudAxisNames); ++Axis)
    {
        auto* Round = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("Round"));
        Wire(Pin(Vector, HudAxisNames[Axis]), Round, TEXT("A"));
        auto* Limb = Math(Graph, TEXT("Subtract_IntInt"), Pin(Round, TEXT("ReturnValue")), HudAxisOrigins[Axis]);
        auto* Range = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("InRange_IntInt"));
        Wire(Limb, Range, TEXT("Value"));
        Pin(Range, TEXT("Min"))->DefaultValue = TEXT("0");
        Pin(Range, TEXT("Max"))->DefaultValue = HudLimbMaxima[Axis];
        ValidMarker = HudBinary(Graph, TEXT("BooleanAND"), ValidMarker, Pin(Range, TEXT("ReturnValue")));
        auto* Contribution = Math(Graph, TEXT("Multiply_IntInt"), Limb, HudLimbDivisors[Axis]);
        Result = Result ? HudBinary(Graph, TEXT("Add_IntInt"), Result, Contribution) : Contribution;
    }
    return Result;
}

// Add result nodes with a shared return signature.
UK2Node_FunctionResult* HudCountResult(UK2Node_FunctionEntry* Entry, UK2Node_FunctionResult* Model = nullptr)
{
    auto* Item = Model ? Node<UK2Node_FunctionResult>(Entry->GetGraph()) : FBlueprintEditorUtils::FindOrCreateFunctionResultNode(Entry);
    if (Model)
    {
        Item->FunctionReference = Model->FunctionReference;
        Item->AllocateDefaultPins();
    }
    Pin(Item, TEXT("execute"))->BreakAllPinLinks();
    Item->CreateUserDefinedPin(TEXT("ReturnValue"), Type(UEdGraphSchema_K2::PC_Int), EGPD_Input)->DefaultValue = TEXT("0");
    return Item;
}

// Resolve the visible count from stock actors owned by this controller and pawn.
void MakeHudTransportLookup(UBlueprint* InitCave)
{
    auto* Entry = Function(InitCave, HudTransportLookupName);
    auto* Graph = Entry->GetGraph();
    auto* Controller = Entry->CreateUserDefinedPin(TEXT("Controller"), Type(UEdGraphSchema_K2::PC_Object, APlayerController::StaticClass()), EGPD_Output);
    auto* Empty = HudCountResult(Entry);
    auto* Found = HudCountResult(Entry, Empty);
    auto* HasController = Branch(Graph, Pin(Entry, TEXT("then")), Valid(Graph, Controller));
    Wire(Pin(HasController, TEXT("else")), Empty, TEXT("execute"));
    auto* Pawn = HudGet(Graph, AController::StaticClass(), TEXT("K2_GetPawn"), Controller);
    auto* HasPawn = Branch(Graph, Pin(HasController, TEXT("then")), Valid(Graph, Pawn));
    Wire(Pin(HasPawn, TEXT("else")), Empty, TEXT("execute"));

    auto* Actors = Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetAllActorsOfClass"), Pin(HasPawn, TEXT("then")));
    Pin(Actors, TEXT("ActorClass"))->DefaultObject = ATargetPoint::StaticClass();
    Wire(Controller, Actors, TEXT("WorldContextObject"));
    auto* StandardMacros = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
    check(StandardMacros);
    auto** Member = StandardMacros->MacroGraphs.FindByPredicate([](const UEdGraph* Candidate) {
        return Candidate && Candidate->GetFName() == TEXT("ForEachLoop");
    });
    check(Member);
    auto* Each = Node<UK2Node_MacroInstance>(Graph);
    Each->SetMacroGraph(*Member);
    Each->AllocateDefaultPins();
    Wire(Pin(Actors, TEXT("then")), Each, TEXT("Exec"));
    Wire(Pin(Actors, TEXT("OutActors")), Each, TEXT("Array"));
    Wire(Pin(Each, TEXT("Completed")), Empty, TEXT("execute"));

    auto* Marker = Pin(Each, TEXT("Array Element"));
    auto* SameOwner = HudBinary(Graph, TEXT("EqualEqual_ObjectObject"),
        HudGet(Graph, AActor::StaticClass(), TEXT("GetOwner"), Marker), Controller);
    auto* SamePawn = HudBinary(Graph, TEXT("EqualEqual_ObjectObject"),
        Read(Graph, TEXT("Instigator"), AActor::StaticClass(), Marker), Pawn);
    auto* IsRecipient = Branch(Graph, Pin(Each, TEXT("LoopBody")), HudBinary(Graph, TEXT("BooleanAND"), SameOwner, SamePawn));
    UEdGraphPin* ValidMarker = nullptr;
    auto* Count = DecodeHudTransport(Graph, Controller, Marker, ValidMarker);
    auto* Matched = Branch(Graph, Pin(IsRecipient, TEXT("then")), ValidMarker);
    auto* HasLayers = Branch(Graph, Pin(Matched, TEXT("then")), Math(Graph, TEXT("Greater_IntInt"), Count, TEXT("1")));
    Wire(Pin(HasLayers, TEXT("then")), Found, TEXT("execute"));
    Wire(Count, Found, TEXT("ReturnValue"));
}
