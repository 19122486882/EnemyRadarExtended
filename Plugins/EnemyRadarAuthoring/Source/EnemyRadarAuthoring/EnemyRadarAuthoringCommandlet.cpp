#include "EnemyRadarAuthoringCommandlet.h"

#include "AssetRegistryModule.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Components/SpinBox.h"
#include "Engine/TargetPoint.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "WidgetBlueprint.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "EdGraphSchema_K2.h"

#include "Components/CheckBox.h"
#include "K2Node_CallFunction.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_CallArrayFunction.h"
#include "K2Node_EnumEquality.h"
#include "K2Node_VariableGet.h"
#include "K2Node_GetArrayItem.h"
#include "K2Node_VariableSet.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Kismet/KismetArrayLibrary.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetTextLibrary.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_MakeArray.h"
#include "K2Node_MakeStruct.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_Event.h"
#include "GameFramework/SaveGame.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_MacroInstance.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, EnemyRadarAuthoring)

namespace
{
template<typename NodeType>
NodeType* AddNode(UEdGraph* Graph, int32 X, int32 Y)
{
    NodeType* Node = NewObject<NodeType>(Graph);
    Graph->AddNode(Node, false, false);
    Node->CreateNewGuid();
    Node->NodePosX = X;
    Node->NodePosY = Y;
    return Node;
}

UK2Node_CallFunction* Call(UEdGraph* Graph, UFunction* Function, int32 X, int32 Y)
{
    UK2Node_CallFunction* Node = AddNode<UK2Node_CallFunction>(Graph, X, Y);
    Node->SetFromFunction(Function);
    Node->AllocateDefaultPins();
    return Node;
}

bool Connect(const UEdGraph* Graph, UEdGraphPin* First, UEdGraphPin* Second)
{
    if (First && Second && Graph->GetSchema()->TryCreateConnection(First, Second))
    {
        return true;
    }

    UE_LOG(LogTemp, Error, TEXT("Cannot connect %s to %s"), First ? *First->PinName.ToString() : TEXT("<missing>"),
        Second ? *Second->PinName.ToString() : TEXT("<missing>"));
    return false;
}
}

int32 UEnemyRadarAuthoringCommandlet::Main(const FString& Params)
{
    if (Params.Contains(TEXT("-BoostDirectionWarning")))
    {
        auto* Hud=LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/EnemyRadarExtended/WBP_EnemyRadar.WBP_EnemyRadar"));
        auto* Page=LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/EnemyRadarExtended/WBP_RadarSettings.WBP_RadarSettings"));
        if (!Hud || !Page) { return 1; }
        auto* Ring=Cast<UCanvasPanel>(Hud->WidgetTree->FindWidget(TEXT("DirectionRing")));
        auto* Spin=Cast<USpinBox>(Page->WidgetTree->FindWidget(TEXT("DirectionIntensity")));
        if (!Ring || Ring->GetChildrenCount()!=8 || !Spin) { return 1; }
        for (auto* Segment : Ring->GetAllChildren())
        {
            auto* Slot=CastChecked<UCanvasPanelSlot>(Segment->Slot);
            Slot->SetSize(FVector2D(88,18));
            Segment->SetRenderTransformPivot(FVector2D(.5f,.5f+165.f/18.f));
        }
        Spin->SetMaxSliderValue(150);
        Spin->SetMaxValue(150);
        auto* Events=Page->UbergraphPages[0];
        TArray<UK2Node_CustomEvent*> CustomEvents;
        Events->GetNodesOfClass(CustomEvents);
        auto** Apply=CustomEvents.FindByPredicate([](const auto* N){
            return N->CustomFunctionName==TEXT("ApplyDirectionIntensity");
        });
        if (!Apply) { return 1; }
        TArray<UK2Node_CallFunction*> SettingsCalls;
        Events->GetNodesOfClass(SettingsCalls);
        auto** Clamp=SettingsCalls.FindByPredicate([](const auto* N){
            auto* Value=N->FindPin(TEXT("Value"));
            return N->FunctionReference.GetMemberName()==TEXT("FClamp") && Value
                && Value->LinkedTo.ContainsByPredicate([](const auto* Pin){return Pin->PinName==TEXT("NewIntensity")
                    && Cast<UK2Node_CustomEvent>(Pin->GetOwningNode())
                    && CastChecked<UK2Node_CustomEvent>(Pin->GetOwningNode())->CustomFunctionName==TEXT("ApplyDirectionIntensity");});
        });
        if (!Clamp) { UE_LOG(LogTemp,Error,TEXT("Intensity clamp missing")); return 1; }
        (*Clamp)->FindPinChecked(TEXT("Max"))->DefaultValue=TEXT("150");
        auto** Draw=Hud->FunctionGraphs.FindByPredicate([](const auto* G){return G->GetFName()==TEXT("DrawRadarTeam");});
        if (!Draw) { return 1; }
        TArray<UK2Node_CallFunction*> Calls;
        (*Draw)->GetNodesOfClass(Calls);
        auto** Map=Calls.FindByPredicate([](const auto* N){return N->FunctionReference.GetMemberName()==TEXT("MapRangeClamped") && N->FindPinChecked(TEXT("OutRangeB"))->DefaultValue==TEXT("0.15");});
        if (!Map) { return 1; }
        auto** Divide=Calls.FindByPredicate([](const auto* N){
            auto* A=N->FindPin(TEXT("A"));
            return N->FunctionReference.GetMemberName()==TEXT("Divide_FloatFloat") && A
                && A->LinkedTo.ContainsByPredicate([](const auto* Pin){return Pin->PinName==TEXT("DirectionIntensity");});
        });
        if (!Divide) { UE_LOG(LogTemp,Error,TEXT("Intensity scale missing")); return 1; }
        (*Divide)->FindPinChecked(TEXT("B"))->DefaultValue=TEXT("150");
        (*Map)->FindPinChecked(TEXT("OutRangeB"))->DefaultValue=TEXT("0.5");
        check(100.f/150.f*.5f > .15f);
        for (UBlueprint* BP : {Hud,Page})
        {
            FKismetEditorUtilities::CompileBlueprint(BP);
            auto* Pkg=BP->GetOutermost();
            const auto File=FPackageName::LongPackageNameToFilename(Pkg->GetName(),FPackageName::GetAssetPackageExtension());
            if (BP->Status==BS_Error || !UPackage::SavePackage(Pkg,BP,RF_Public|RF_Standalone,*File)) { return 1; }
        }
        return 0;
    }

    if (Params.Contains(TEXT("-AlignRadarSettings")))
    {
        auto* Page=LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/EnemyRadarExtended/WBP_RadarSettings.WBP_RadarSettings"));
        if (!Page) { return 1; }
        const auto Place=[&](FName Name,float X,float Y,float Width,float Height)
        {
            auto* Widget=Page->WidgetTree->FindWidget(Name);
            auto* Slot=Widget ? Cast<UCanvasPanelSlot>(Widget->Slot) : nullptr;
            if (!Slot) { return false; }
            Slot->SetAutoSize(false);
            Slot->SetAnchors(FAnchors(0,0));
            Slot->SetAlignment(FVector2D::ZeroVector);
            Slot->SetOffsets(FMargin(X,Y,Width,Height));
            const auto Box=Slot->GetOffsets();
            return Box.Left==X && Box.Top==Y && Box.Right==Width && Box.Bottom==Height;
        };
        struct FRow { const TCHAR* Label; const TCHAR* Input; const TCHAR* Text; int32 Y; };
        const FRow Rows[] = {
            {TEXT("PositionXLabel"),TEXT("PositionX"),TEXT("Horizontal position (%)"),42},
            {TEXT("PositionYLabel"),TEXT("PositionY"),TEXT("Vertical position (%)"),80},
            {TEXT("RefreshRateLabel"),TEXT("RefreshRate"),TEXT("Refresh rate (Hz)"),118},
            {TEXT("OpacityLabel"),TEXT("RadarOpacityInput"),TEXT("Radar opacity (%)"),156},
            {TEXT("RadarSizeLabel"),TEXT("RadarSize"),TEXT("Radar size (%)"),194},
            {TEXT("ShowBorderLabel"),TEXT("ShowBorder"),TEXT("Show border"),232},
            {TEXT("MarkerSizeLabel"),TEXT("MarkerSize"),TEXT("Marker size (%)"),344},
            {TEXT("MarkerOpacityLabel"),TEXT("MarkerOpacity"),TEXT("Marker opacity (%)"),382},
            {TEXT("ShowTeamLabel"),TEXT("ShowTeam"),TEXT("Show teammates"),420},
            {TEXT("SteadyMarkersLabel"),TEXT("SteadyMarkers"),TEXT("Steady markers (0 / 1)"),458},
            {TEXT("DirectionIntensityLabel"),TEXT("DirectionIntensity"),TEXT("Intensity (%) · 0 = off"),532},
            {TEXT("DirectionArcLimitLabel"),TEXT("DirectionArcLimit"),TEXT("Maximum arcs"),570},
            {TEXT("DirectionArcStyleLabel"),TEXT("DirectionArcStyle"),TEXT("Arc style: 0 Arc / 1 Glow / 2 Tip"),608}
        };
        if (!Place(TEXT("RadarRangeLabel"),16,270,306,32) || !Place(TEXT("RadarRangeMetres"),346,270,150,32)) { return 1; }
        if (!Place(TEXT("RadarHeading"),16,12,306,24)
            || !Place(TEXT("MarkersHeading"),16,314,306,24)
            || !Place(TEXT("DirectionHeading"),16,502,306,24)) { return 1; }
        int32 PreviousBottom=36;
        for (const auto& Row : Rows)
        {
            if (Row.Y < PreviousBottom) { return 1; }
            PreviousBottom=Row.Y+32;
        }
        for (const auto& Row : Rows)
        {
            if (!Place(Row.Label,16,Row.Y,306,32) || !Place(Row.Input,346,Row.Y,150,32))
            {
                UE_LOG(LogTemp,Error,TEXT("Missing or invalid settings row: %s"),Row.Label);
                return 1;
            }
            auto* Label=CastChecked<UTextBlock>(Page->WidgetTree->FindWidget(Row.Label));
            Label->SetText(FText::FromString(Row.Text));
            auto Font=Label->Font;
            Font.Size=Row.Y==608 ? 16 : 19;
            Label->SetFont(Font);
        }
        FKismetEditorUtilities::CompileBlueprint(Page);
        auto* Package=Page->GetOutermost();
        const auto File=FPackageName::LongPackageNameToFilename(Package->GetName(),FPackageName::GetAssetPackageExtension());
        return Page->Status!=BS_Error && UPackage::SavePackage(Package,Page,RF_Public|RF_Standalone,*File) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-SlideDirectionSegments")))
    {
        auto* Hud = LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/EnemyRadarExtended/WBP_EnemyRadar.WBP_EnemyRadar"));
        auto* Ring = Hud ? Cast<UCanvasPanel>(Hud->WidgetTree->FindWidget(TEXT("DirectionRing"))) : nullptr;
        if (!Ring || Ring->GetChildrenCount()!=8) { return 1; }
        for (auto* Widget : Ring->GetAllChildren())
        {
            auto* Slot=CastChecked<UCanvasPanelSlot>(Widget->Slot);
            Slot->SetPosition(FVector2D(200,35));
            Widget->SetRenderTransformPivot(FVector2D(.5f, .5f+165.f/Slot->GetSize().Y));
            Widget->SetRenderTransformAngle(0);
        }
        auto** Found=Hud->FunctionGraphs.FindByPredicate([](const auto* G){return G->GetFName()==TEXT("DrawRadarTeam");});
        if (!Found) { return 1; }
        auto* G=*Found;
        TArray<UK2Node_CallFunction*> Calls;
        G->GetNodesOfClass(Calls);
        const auto Find=[&](FName Name)->UK2Node_CallFunction* {
            auto** N=Calls.FindByPredicate([&](auto* C){return C->FunctionReference.GetMemberName()==Name;});
            return N ? *N : nullptr;
        };
        const auto Exec=UEdGraphSchema_K2::PN_Execute;
        const auto Then=UEdGraphSchema_K2::PN_Then;
        const auto Self=UEdGraphSchema_K2::PN_Self;
        auto* Max=Find(TEXT("FMax"));
        auto* Angle=Find(TEXT("DegAtan2"));
        if (!Max || !Angle || Max->GetReturnValuePin()->LinkedTo.Num()!=1) { return 1; }
        auto* Paint=CastChecked<UK2Node_CallFunction>(Max->GetReturnValuePin()->LinkedTo[0]->GetOwningNode());
        auto* Before=Paint->FindPinChecked(Exec);
        auto* Target=Paint->FindPinChecked(Self);
        auto* Current=Max->FindPinChecked(TEXT("A"));
        auto* Incoming=Max->FindPinChecked(TEXT("B"));
        if (Before->LinkedTo.Num()!=1 || Target->LinkedTo.Num()!=1 || Current->LinkedTo.Num()!=1 || Incoming->LinkedTo.Num()!=1) { return 1; }
        auto* Previous=Before->LinkedTo[0];
        auto* Widget=Target->LinkedTo[0];
        auto* Brightness=Incoming->LinkedTo[0];
        auto* Compare=Call(G,UKismetMathLibrary::StaticClass()->FindFunctionByName(TEXT("GreaterEqual_FloatFloat")),3730,290);
        auto* Gate=AddNode<UK2Node_IfThenElse>(G,3950,0);
        Gate->AllocateDefaultPins();
        auto* Rotate=Call(G,UWidget::StaticClass()->FindFunctionByName(TEXT("SetRenderTransformAngle")),4180,0);
        Before->BreakAllPinLinks();
        Max->FindPinChecked(TEXT("ReturnValue"))->BreakAllPinLinks();
        if (!Connect(G,Current->LinkedTo[0],Compare->FindPin(TEXT("B")))
            || !Connect(G,Brightness,Compare->FindPin(TEXT("A")))
            || !Connect(G,Previous,Gate->FindPin(Exec))
            || !Connect(G,Compare->GetReturnValuePin(),Gate->GetConditionPin())
            || !Connect(G,Gate->GetThenPin(),Rotate->FindPin(Exec))
            || !Connect(G,Widget,Rotate->FindPin(Self))
            || !Connect(G,Angle->GetReturnValuePin(),Rotate->FindPin(TEXT("Angle")))
            || !Connect(G,Rotate->FindPin(Then),Before)
            || !Connect(G,Brightness,Paint->FindPin(TEXT("InOpacity")))) { return 1; }
        Max->BreakAllNodeLinks();
        G->RemoveNode(Max);
        FKismetEditorUtilities::CompileBlueprint(Hud);
        auto* Pkg=Hud->GetOutermost();
        const auto File=FPackageName::LongPackageNameToFilename(Pkg->GetName(),FPackageName::GetAssetPackageExtension());
        return Hud->Status!=BS_Error && UPackage::SavePackage(Pkg,Hud,RF_Public|RF_Standalone,*File) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-RoundDirectionSegments")))
    {
        auto* Hud = LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/EnemyRadarExtended/WBP_EnemyRadar.WBP_EnemyRadar"));
        auto* Ring = Hud ? Cast<UCanvasPanel>(Hud->WidgetTree->FindWidget(TEXT("DirectionRing"))) : nullptr;
        if (!Ring || Ring->GetChildrenCount()!=8) { return 1; }
        const FString Path(TEXT("/Game/EnemyRadarExtended/T_DirectionArc"));
        auto* Package = CreatePackage(*Path);
        auto* Texture = NewObject<UTexture2D>(Package,TEXT("T_DirectionArc"),RF_Public|RF_Standalone);
        constexpr int32 Width=136, Height=36;
        TArray<FColor> Pixels;
        for (int32 Y=0; Y<Height; ++Y)
        {
            for (int32 X=0; X<Width; ++X)
            {
                const float Across=(X+.5f)/2-34;
                const float Radial=165+9-(Y+.5f)/2;
                const float Radius=FMath::Sqrt(FMath::Square(Across)+FMath::Square(Radial));
                const float Angle=FMath::Abs(FMath::Atan2(Across,Radial));
                const float Stroke=FMath::Clamp(3.5f-FMath::Abs(Radius-165),0.f,1.f);
                const float Tip=FMath::Clamp((.19f-Angle)/.055f,0.f,1.f);
                Pixels.Emplace(255,255,255,FMath::RoundToInt(255*Stroke*Tip));
            }
        }
        if (Pixels[0].A || Pixels[18*Width+68].A!=255 || Pixels[18*Width].A) { return 1; }
        Texture->Source.Init(Width,Height,1,1,TSF_BGRA8,reinterpret_cast<const uint8*>(Pixels.GetData()));
        Texture->CompressionSettings=TC_EditorIcon;
        Texture->MipGenSettings=TMGS_NoMipmaps;
        Texture->PostEditChange();
        FAssetRegistryModule::AssetCreated(Texture);
        const auto Save = [](UObject* Object)
        {
            auto* Pkg=Object->GetOutermost();
            const auto File=FPackageName::LongPackageNameToFilename(Pkg->GetName(),FPackageName::GetAssetPackageExtension());
            return UPackage::SavePackage(Pkg,Object,RF_Public|RF_Standalone,*File);
        };
        if (!Save(Texture)) { return 1; }
        for (auto* Widget : Ring->GetAllChildren())
        {
            auto* Segment=Cast<UBorder>(Widget);
            auto* Slot=Cast<UCanvasPanelSlot>(Widget->Slot);
            if (!Segment || !Slot) { return 1; }
            Segment->SetBrushFromTexture(Texture);
            Slot->SetSize(FVector2D(68,18));
        }
        FKismetEditorUtilities::CompileBlueprint(Hud);
        return Hud->Status!=BS_Error && Save(Hud) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-AddDirectionHud")))
    {
        auto* Hud = LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/EnemyRadarExtended/WBP_EnemyRadar.WBP_EnemyRadar"));
        auto* Macros = LoadObject<UBlueprint>(nullptr,TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
        if (!Hud || !Macros) { return 1; }
        auto** Found = Hud->FunctionGraphs.FindByPredicate([](const auto* G){return G->GetFName()==TEXT("DrawRadarTeam");});
        auto** Macro = Macros->MacroGraphs.FindByPredicate([](const auto* G){return G->GetFName()==TEXT("ForEachLoop");});
        auto* Root = Cast<UCanvasPanel>(Hud->WidgetTree->RootWidget);
        if (!Found || !Macro || !Root) { return 1; }
        auto* Ring = Hud->WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(),TEXT("DirectionRing"));
        Ring->bIsVariable = true;
        Ring->SetVisibility(ESlateVisibility::HitTestInvisible);
        auto* RingSlot = Root->AddChildToCanvas(Ring);
        RingSlot->SetAnchors(FAnchors(.5f,.5f));
        RingSlot->SetAlignment(FVector2D(.5f,.5f));
        RingSlot->SetSize(FVector2D(400,400));
        for (int32 Index=0; Index<8; ++Index)
        {
            const float Angle = Index * PI / 4;
            auto* Segment = Hud->WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(),
                FName(*FString::Printf(TEXT("Direction%02d"),Index)));
            Segment->SetBrushColor(FLinearColor(1,.035f,.025f,1));
            Segment->SetRenderOpacity(0);
            Segment->SetRenderTransformAngle(Index*45.f);
            auto* Slot = Ring->AddChildToCanvas(Segment);
            Slot->SetAlignment(FVector2D(.5f,.5f));
            Slot->SetPosition(FVector2D(200+FMath::Sin(Angle)*165,200-FMath::Cos(Angle)*165));
            Slot->SetSize(FVector2D(44,6));
        }
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Hud);
        FKismetEditorUtilities::CompileBlueprint(Hud);
        if (Hud->Status==BS_Error) { return 1; }
        auto* G = *Found;
        const auto Self=UEdGraphSchema_K2::PN_Self;
        const auto Exec=UEdGraphSchema_K2::PN_Execute;
        const auto Then=UEdGraphSchema_K2::PN_Then;
        TArray<UK2Node_CallFunction*> Calls;
        G->GetNodesOfClass(Calls);
        const auto Find=[&](FName Name){
            auto** N=Calls.FindByPredicate([&](auto* C){return C->FunctionReference.GetMemberName()==Name;});
            return N ? *N : nullptr;
        };
        const auto Fn=[&](UClass* C,FName N){return Call(G,C->FindFunctionByName(N),0,0);};
        const auto Math=[&](FName N){return Fn(UKismetMathLibrary::StaticClass(),N);};
        const auto Get=[&](FName N){
            auto* Node=AddNode<UK2Node_VariableGet>(G,0,0);
            Node->VariableReference.SetSelfMember(N);
            Node->AllocateDefaultPins();
            return Node->GetValuePin();
        };
        auto* Position=Find(TEXT("SetPosition"));
        auto* Components=Find(TEXT("BreakVector"));
        auto* Delta=Find(TEXT("Subtract_VectorVector"));
        auto* IsHostile=Find(TEXT("EqualEqual_ObjectObject"));
        if (!Position || !Components || !Delta || !IsHostile || Position->FindPinChecked(Then)->LinkedTo.Num()!=1) { return 1; }
        auto* HostileGate=Cast<UK2Node_IfThenElse>(Position->FindPinChecked(Then)->LinkedTo[0]->GetOwningNode());
        if (!HostileGate || HostileGate->GetThenPin()->LinkedTo.Num()!=1) { return 1; }
        auto* OldOpacity=HostileGate->GetThenPin()->LinkedTo[0]->GetOwningNode();
        OldOpacity->BreakAllNodeLinks();
        G->RemoveNode(OldOpacity);

        auto* Children=Fn(UPanelWidget::StaticClass(),TEXT("GetAllChildren"));
        auto* Reset=AddNode<UK2Node_MacroInstance>(G,0,0);
        Reset->SetMacroGraph(*Macro);
        Reset->AllocateDefaultPins();
        auto* Clear=Fn(UWidget::StaticClass(),TEXT("SetRenderOpacity"));
        Clear->FindPinChecked(TEXT("InOpacity"))->DefaultValue=TEXT("0");
        TArray<UK2Node_FunctionEntry*> Entries;
        G->GetNodesOfClass(Entries);
        if (Entries.Num()!=1 || Entries[0]->FindPinChecked(Then)->LinkedTo.Num()!=1) { return 1; }
        auto* Start=Entries[0]->FindPinChecked(Then);
        auto* Draw=Start->LinkedTo[0];
        Start->BreakAllPinLinks();
        auto* ResetGate=AddNode<UK2Node_IfThenElse>(G,0,0);
        ResetGate->AllocateDefaultPins();
        if (!Connect(G,Get(TEXT("DirectionRing")),Children->FindPin(Self))
            || !Connect(G,Start,ResetGate->FindPin(Exec))
            || !Connect(G,IsHostile->GetReturnValuePin(),ResetGate->GetConditionPin())
            || !Connect(G,ResetGate->GetElsePin(),Draw)
            || !Connect(G,ResetGate->GetThenPin(),Reset->FindPin(TEXT("Exec")))
            || !Connect(G,Children->GetReturnValuePin(),Reset->FindPin(TEXT("Array")))
            || !Connect(G,Reset->FindPin(TEXT("Array Element")),Clear->FindPin(Self))
            || !Connect(G,Reset->FindPin(TEXT("LoopBody")),Clear->FindPin(Exec))
            || !Connect(G,Reset->FindPin(TEXT("Completed")),Draw)) { return 1; }

        const auto Scalar=[&](FName Op,UEdGraphPin* Input,const TCHAR* B)->UEdGraphPin*
        {
            auto* N=Math(Op);
            N->FindPinChecked(TEXT("B"))->DefaultValue=B;
            return Connect(G,Input,N->FindPin(TEXT("A"))) ? N->GetReturnValuePin() : nullptr;
        };
        auto* Angle=Math(TEXT("DegAtan2"));
        auto* Round=Math(TEXT("Round"));
        auto* Item=AddNode<UK2Node_GetArrayItem>(G,0,0);
        Item->AllocateDefaultPins();
        auto* Distance=Math(TEXT("VSizeXY"));
        auto* Strength=Math(TEXT("MapRangeClamped"));
        Strength->FindPinChecked(TEXT("InRangeA"))->DefaultValue=TEXT("0");
        Strength->FindPinChecked(TEXT("InRangeB"))->DefaultValue=TEXT("1000");
        Strength->FindPinChecked(TEXT("OutRangeA"))->DefaultValue=TEXT("1");
        Strength->FindPinChecked(TEXT("OutRangeB"))->DefaultValue=TEXT("0.15");
        auto* Scale=Math(TEXT("Multiply_FloatFloat"));
        auto* Current=Fn(UWidget::StaticClass(),TEXT("GetRenderOpacity"));
        auto* Max=Math(TEXT("FMax"));
        auto* Paint=Fn(UWidget::StaticClass(),TEXT("SetRenderOpacity"));
        if (!Connect(G,Components->FindPin(TEXT("Y")),Angle->FindPin(TEXT("Y")))
            || !Connect(G,Components->FindPin(TEXT("X")),Angle->FindPin(TEXT("X")))
            || !Connect(G,Scalar(TEXT("Divide_FloatFloat"),Scalar(TEXT("Add_FloatFloat"),Angle->GetReturnValuePin(),TEXT("360")),TEXT("45")),Round->FindPin(TEXT("A")))
            || !Connect(G,Children->GetReturnValuePin(),Item->GetTargetArrayPin())
            || !Connect(G,Scalar(TEXT("Percent_IntInt"),Round->GetReturnValuePin(),TEXT("8")),Item->GetIndexPin())
            || !Connect(G,Delta->GetReturnValuePin(),Distance->FindPin(TEXT("A")))
            || !Connect(G,Scalar(TEXT("Multiply_FloatFloat"),Get(TEXT("RadarRangeMetres")),TEXT("100")),Strength->FindPin(TEXT("InRangeB")))
            || !Connect(G,Distance->GetReturnValuePin(),Strength->FindPin(TEXT("Value")))
            || !Connect(G,Strength->GetReturnValuePin(),Scale->FindPin(TEXT("A")))
            || !Connect(G,Scalar(TEXT("Divide_FloatFloat"),Get(TEXT("DirectionIntensity")),TEXT("100")),Scale->FindPin(TEXT("B")))
            || !Connect(G,Item->GetResultPin(),Current->FindPin(Self))
            || !Connect(G,Current->GetReturnValuePin(),Max->FindPin(TEXT("A")))
            || !Connect(G,Scale->GetReturnValuePin(),Max->FindPin(TEXT("B")))
            || !Connect(G,Item->GetResultPin(),Paint->FindPin(Self))
            || !Connect(G,Max->GetReturnValuePin(),Paint->FindPin(TEXT("InOpacity")))
            || !Connect(G,HostileGate->GetThenPin(),Paint->FindPin(Exec))) { return 1; }
        FKismetEditorUtilities::CompileBlueprint(Hud);
        auto* Package=Hud->GetOutermost();
        const auto File=FPackageName::LongPackageNameToFilename(Package->GetName(),FPackageName::GetAssetPackageExtension());
        return Hud->Status!=BS_Error && UPackage::SavePackage(Package,Hud,RF_Public|RF_Standalone,*File) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-AddDirectionSettings")) || Params.Contains(TEXT("-AddDirectionArcLimit")) || Params.Contains(TEXT("-AddSteadyMarkers")) || Params.Contains(TEXT("-AddArcStyle")))
    {
        auto* Page = LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/EnemyRadarExtended/WBP_RadarSettings.WBP_RadarSettings"));
        auto* Hud = LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/EnemyRadarExtended/WBP_EnemyRadar.WBP_EnemyRadar"));
        auto* Cave = LoadObject<UBlueprint>(nullptr,TEXT("/Game/EnemyRadarExtended/InitCave.InitCave"));
        auto* Preferences = LoadObject<UBlueprint>(nullptr,TEXT("/Game/EnemyRadarExtended/BP_RadarPreferences.BP_RadarPreferences"));
        auto* Rig = LoadObject<UBlueprint>(nullptr,TEXT("/Game/EnemyRadarExtended/InitSpacerig.InitSpacerig"));
        auto* Macros = LoadObject<UBlueprint>(nullptr,TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
        if (!Page || !Hud || !Cave || !Preferences || !Rig || !Macros) { return 1; }
        const bool bLimit = Params.Contains(TEXT("-AddDirectionArcLimit"));
        const bool bSteady = Params.Contains(TEXT("-AddSteadyMarkers"));
        const bool bStyle = Params.Contains(TEXT("-AddArcStyle"));
        const FName Range(bStyle ? TEXT("DirectionArcStyle") : bSteady ? TEXT("SteadyMarkers") : bLimit ? TEXT("DirectionArcLimit") : TEXT("DirectionIntensity"));
        const FName ApplyName(bStyle ? TEXT("ApplyDirectionArcStyle") : bSteady ? TEXT("ApplySteadyMarkers") : bLimit ? TEXT("ApplyDirectionArcLimit") : TEXT("ApplyDirectionIntensity"));
        const FName Exec = UEdGraphSchema_K2::PN_Execute;
        const FName Then = UEdGraphSchema_K2::PN_Then;
        const FName Self = UEdGraphSchema_K2::PN_Self;
        FEdGraphPinType Float;
        Float.PinCategory = UEdGraphSchema_K2::PC_Float;
        for (UBlueprint* BP : {static_cast<UBlueprint*>(Hud),Preferences})
        {
            if (!FBlueprintEditorUtils::AddMemberVariable(BP,Range,Float,bStyle || bSteady ? TEXT("0.0") : bLimit ? TEXT("8.0") : TEXT("65.0"))) { return 1; }
            FKismetEditorUtilities::CompileBlueprint(BP);
            if (BP->Status == BS_Error) { return 1; }
        }
        const auto Fn = [](UEdGraph* G,UClass* Class,FName Name)
        {
            return Call(G,Class->FindFunctionByName(Name),0,0);
        };
        const auto Get = [&](UEdGraph* G,FName Name,UClass* Owner,UEdGraphPin* Object) -> UEdGraphPin*
        {
            auto* N = AddNode<UK2Node_VariableGet>(G,0,0);
            if (Owner) { N->VariableReference.SetExternalMember(Name,Owner); }
            else { N->VariableReference.SetSelfMember(Name); }
            N->AllocateDefaultPins();
            return (!Object || Connect(G,Object,N->FindPin(Self))) ? N->GetValuePin() : nullptr;
        };
        const auto Set = [&](UEdGraph* G,UClass* Owner,UEdGraphPin* Object,UEdGraphPin* Before,UEdGraphPin* Value) -> UEdGraphPin*
        {
            auto* N = AddNode<UK2Node_VariableSet>(G,0,0);
            N->VariableReference.SetExternalMember(Range,Owner);
            N->AllocateDefaultPins();
            return Connect(G,Object,N->FindPin(Self)) && Connect(G,Before,N->FindPin(Exec))
                && Connect(G,Value,N->FindPin(Range)) ? N->FindPin(Then) : nullptr;
        };
        auto* Root = CastChecked<UCanvasPanel>(Page->WidgetTree->RootWidget);
        const auto AddHeading = [&](FName Name,const TCHAR* Text,float Y)
        {
            auto* Heading = Page->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(),Name);
            Heading->SetText(FText::FromString(Text));
            auto Font = Heading->Font;
            Font.Size = 17;
            Heading->SetFont(Font);
            Heading->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f,0.58f,0.16f)));
            auto* Slot = Root->AddChildToCanvas(Heading);
            Slot->SetPosition(FVector2D(16,Y));
            Slot->SetSize(FVector2D(400,26));
        };
        if (!bLimit && !bSteady && !bStyle) for (auto* Child : Root->GetAllChildren())
        {
            auto* Slot = CastChecked<UCanvasPanelSlot>(Child->Slot);
            const auto Position = Slot->GetPosition();
            Slot->SetPosition(Position + FVector2D(0,Position.Y >= 246 ? 56 : 28));
        }
        if (!bLimit && !bSteady && !bStyle) AddHeading(TEXT("RadarHeading"),TEXT("Radar"),9);
        if (!bLimit && !bSteady && !bStyle) AddHeading(TEXT("MarkersHeading"),TEXT("Markers"),274);
        float Y = 16;
        if (!bLimit && !bSteady && !bStyle) for (auto* Child : Root->GetAllChildren())
        {
            auto* Slot = CastChecked<UCanvasPanelSlot>(Child->Slot);
            Y = FMath::Max(Y,Slot->GetPosition().Y + 46);
        }
        if (!bLimit && !bSteady && !bStyle) { AddHeading(TEXT("DirectionHeading"),TEXT("Directional warning"),Y); Y += 29; }
        if (bStyle) { Y = 608; }
        auto* Label = Page->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(),bStyle ? TEXT("DirectionArcStyleLabel") : bSteady ? TEXT("SteadyMarkersLabel") : bLimit ? TEXT("DirectionArcLimitLabel") : TEXT("DirectionIntensityLabel"));
        Label->SetText(FText::FromString((bStyle ? TEXT("Arc style (0 Arc / 1 Glow / 2 Tip)") : bSteady ? TEXT("Steady markers (0 off, 1 on)") : bLimit ? TEXT("Maximum arcs") : TEXT("Intensity (%) · 0 = off"))));
        auto Font = Label->Font;
        Font.Size = bStyle ? 17 : 21;
        Label->SetFont(Font);
        auto* LabelSlot = Root->AddChildToCanvas(Label);
        LabelSlot->SetPosition(FVector2D(16,Y));
        LabelSlot->SetSize(FVector2D(310,34));
        auto* Spin = Page->WidgetTree->ConstructWidget<USpinBox>(USpinBox::StaticClass(),Range);
        Spin->bIsVariable = true;
        Spin->SetMinValue(bLimit ? 1 : 0); Spin->SetMinSliderValue(bLimit ? 1 : 0);
        Spin->SetMaxValue(bStyle ? 2 : bSteady ? 1 : bLimit ? 8 : 100); Spin->SetMaxSliderValue(bStyle ? 2 : bSteady ? 1 : bLimit ? 8 : 100);
        Spin->SetDelta(1); Spin->SetValue(bStyle || bSteady ? 0 : bLimit ? 8 : 65);
        auto* SpinSlot = Root->AddChildToCanvas(Spin);
        SpinSlot->SetPosition(FVector2D(354,Y));
        SpinSlot->SetSize(FVector2D(150,34));
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Page);
        FKismetEditorUtilities::CompileBlueprint(Page);
        if (Page->Status == BS_Error) { return 1; }

        UEdGraph* Macro = nullptr;
        for (auto* G : Macros->MacroGraphs)
        {
            if (G->GetFName() == TEXT("ForEachLoop")) { Macro = G; }
        }
        if (!Macro) { return 1; }
        auto* G = Page->UbergraphPages[0];
        auto* Apply = AddNode<UK2Node_CustomEvent>(G,0,10600);
        Apply->CustomFunctionName = ApplyName;
        Apply->AllocateDefaultPins();
        auto* Value = Apply->CreateUserDefinedPin(TEXT("NewIntensity"),Float,EGPD_Output);
        auto* Clamp = Fn(G,UKismetMathLibrary::StaticClass(),TEXT("FClamp"));
        Clamp->FindPinChecked(TEXT("Min"))->DefaultValue = bLimit ? TEXT("1") : TEXT("0");
        Clamp->FindPinChecked(TEXT("Max"))->DefaultValue = bStyle ? TEXT("2") : bSteady ? TEXT("1") : bLimit ? TEXT("8") : TEXT("100");
        if (!Connect(G,Value,Clamp->FindPin(TEXT("Value")))) { return 1; }
        auto* Flow = Apply->FindPin(Then);
        for (UBlueprint* BP : {static_cast<UBlueprint*>(Hud)})
        {
            const bool bCave = BP == Cave;
            auto* Find = Fn(G,bCave ? UGameplayStatics::StaticClass() : UWidgetBlueprintLibrary::StaticClass(),
                bCave ? TEXT("GetAllActorsOfClass") : TEXT("GetAllWidgetsOfClass"));
            Find->FindPinChecked(bCave ? TEXT("ActorClass") : TEXT("WidgetClass"))->DefaultObject = BP->GeneratedClass;
            auto* Loop = AddNode<UK2Node_MacroInstance>(G,0,0);
            Loop->SetMacroGraph(Macro);
            Loop->AllocateDefaultPins();
            auto* Cast = AddNode<UK2Node_DynamicCast>(G,0,0);
            Cast->TargetType = BP->GeneratedClass;
            Cast->AllocateDefaultPins();
            Cast->SetPurity(false);
            if (!Connect(G,Flow,Find->FindPin(Exec))
                || !Connect(G,Find->FindPin(Then),Loop->FindPin(TEXT("Exec")))
                || !Connect(G,Find->FindPin(bCave ? TEXT("OutActors") : TEXT("FoundWidgets")),Loop->FindPin(TEXT("Array")))
                || !Connect(G,Loop->FindPin(TEXT("Array Element")),Cast->GetCastSourcePin())
                || !Connect(G,Loop->FindPin(TEXT("LoopBody")),Cast->GetExecPin())
                || !Set(G,BP->GeneratedClass,Cast->GetCastResultPin(),Cast->GetValidCastPin(),Clamp->GetReturnValuePin())) { return 1; }
            Flow = Loop->FindPin(TEXT("Completed"));
        }
        FKismetEditorUtilities::CompileBlueprint(Page);
        if (Page->Status == BS_Error) { return 1; }
        auto* Control = FindFProperty<FObjectProperty>(Page->GeneratedClass,Range);
        if (!Control) { return 1; }
        for (const FName Delegate : {FName(TEXT("OnValueChanged")),FName(TEXT("OnValueCommitted")),FName(TEXT("OnEndSliderMovement"))})
        {
            auto* Event = AddNode<UK2Node_ComponentBoundEvent>(G,0,0);
            Event->InitializeComponentBoundEventParams(Control,FindFProperty<FMulticastDelegateProperty>(USpinBox::StaticClass(),Delegate));
            Event->AllocateDefaultPins();
            const bool bLive = Delegate == TEXT("OnValueChanged");
            auto* CallApply = Fn(G,Page->GeneratedClass,bLive ? ApplyName : FName(TEXT("SaveRadarPreferences")));
            if (!Connect(G,Event->FindPin(Then),CallApply->FindPin(Exec))
                || (bLive && !Connect(G,Event->FindPin(TEXT("InValue")),CallApply->FindPin(TEXT("NewIntensity"))))) { return 1; }
        }
        int32 PersistenceGraphs = 0;
        for (auto* Graph : Page->FunctionGraphs)
        {
            const bool bSave = Graph->GetFName() == TEXT("SaveRadarPreferences");
            if (!bSave && Graph->GetFName() != TEXT("RestoreRadarPreferences")) { continue; }
            TArray<UK2Node_DynamicCast*> Casts;
            Graph->GetNodesOfClass(Casts);
            TArray<UK2Node_CallFunction*> Calls;
            Graph->GetNodesOfClass(Calls);
            if (Casts.Num() != 1) { return 1; }
            for (auto* N : Calls)
            {
                const FName Name = N->FunctionReference.GetMemberName();
                if (Name == TEXT("SaveGameToSlot") || Name == TEXT("LoadGameFromSlot"))
                {
                    N->FindPinChecked(TEXT("SlotName"))->DefaultValue = TEXT("EnemyRadarExtendedPreferences");
                }
            }
            auto* Data = Casts[0]->GetCastResultPin();
            auto* Before = Casts[0]->GetValidCastPin();
            const auto Next = Before->LinkedTo;
            Before->BreakAllPinLinks();
            auto* SpinValue = Get(Graph,Range,nullptr,nullptr);
            if (bSave)
            {
                auto* Read = Fn(Graph,USpinBox::StaticClass(),TEXT("GetValue"));
                if (!Connect(Graph,SpinValue,Read->FindPin(Self))) { return 1; }
                Before = Set(Graph,Preferences->GeneratedClass,Data,Before,Read->GetReturnValuePin());
            }
            else
            {
                auto* Saved = Get(Graph,Range,Preferences->GeneratedClass,Data);
                auto* Update = Fn(Graph,USpinBox::StaticClass(),TEXT("SetValue"));
                auto* ApplySaved = Fn(Graph,Page->GeneratedClass,ApplyName);
                if (!Connect(Graph,Before,Update->FindPin(Exec))
                    || !Connect(Graph,SpinValue,Update->FindPin(Self))
                    || !Connect(Graph,Saved,Update->FindPin(TEXT("NewValue")))
                    || !Connect(Graph,Update->FindPin(Then),ApplySaved->FindPin(Exec))
                    || !Connect(Graph,Saved,ApplySaved->FindPin(TEXT("NewIntensity")))) { return 1; }
                Before = ApplySaved->FindPin(Then);
            }
            for (auto* Pin : Next) { if (!Connect(Graph,Before,Pin)) { return 1; } }
            ++PersistenceGraphs;
        }
        if (PersistenceGraphs != 2) { return 1; }
        if (bStyle)
        {
            auto** Graph = Hud->FunctionGraphs.FindByPredicate([](const auto* G){return G->GetFName()==TEXT("DrawRadarTeam");});
            if (!Graph) { return 1; }
            auto* Draw = *Graph;
            TArray<UK2Node_CallFunction*> Calls;
            Draw->GetNodesOfClass(Calls);
            auto** Rotate = Calls.FindByPredicate([](const auto* N){
                return N->FunctionReference.GetMemberName()==TEXT("SetRenderTransformAngle");
            });
            if (!Rotate) { return 1; }
            auto* Target = (*Rotate)->FindPinChecked(Self);
            auto* BrushFlow = (*Rotate)->FindPinChecked(Then);
            if (Target->LinkedTo.Num()!=1 || BrushFlow->LinkedTo.Num()!=1) { return 1; }
            auto* Next=BrushFlow->LinkedTo[0];
            auto* Border=AddNode<UK2Node_DynamicCast>(Draw,4550,0);
            Border->TargetType=UBorder::StaticClass();
            Border->AllocateDefaultPins();
            Border->SetPurity(false);
            BrushFlow->BreakAllPinLinks();
            if (!Connect(Draw,BrushFlow,Border->GetExecPin())
                || !Connect(Draw,Target->LinkedTo[0],Border->GetCastSourcePin())
                || !Connect(Draw,Border->GetInvalidCastPin(),Next)) { return 1; }
            BrushFlow=Border->GetValidCastPin();
            auto* Style=Fn(Draw,UKismetMathLibrary::StaticClass(),TEXT("Round"));
            if (!Connect(Draw,Get(Draw,Range,nullptr,nullptr),Style->FindPin(TEXT("A")))) { return 1; }
            for (int32 Index=0; Index<3; ++Index)
            {
                const TCHAR* Name=Index==0 ? TEXT("T_DirectionArc") : Index==1 ? TEXT("T_DirectionGlow") : TEXT("T_DirectionTip");
                const FString Path=FString(TEXT("/Game/EnemyRadarExtended/"))+Name;
                auto* Texture=LoadObject<UTexture2D>(nullptr,*(Path+TEXT(".")+Name));
                if (!Texture && Index!=0)
                {
                    auto* Package=CreatePackage(*Path);
                    Texture=NewObject<UTexture2D>(Package,Name,RF_Public|RF_Standalone);
                    TArray<FColor> Pixels;
                    for (int32 PixelY=0; PixelY<36; ++PixelY)
                    {
                        for (int32 X=0; X<136; ++X)
                        {
                            const float Along=(X+.5f)/2-34;
                            const float Radial=174-(PixelY+.5f)/2;
                            const float Offset=FMath::Sqrt(Along*Along+Radial*Radial)-165;
                            const float FromArc=FMath::Abs(Offset);
                            const float Peak=3.f+5.f*FMath::Max(0.f,1.f-FMath::Abs(Along)/9.f);
                            const float End=FMath::Clamp(1-FMath::Abs(Along)/32,0.f,1.f);
                            const float Alpha=Index==1
                                ? FMath::Square(FMath::Clamp(1-FromArc/6,0.f,1.f))*FMath::Sqrt(End)
                                : FMath::Clamp(FMath::Min(FMath::Min(Peak-Offset,Offset+3.f),31.f-FMath::Abs(Along)),0.f,1.f);
                            Pixels.Emplace(255,255,255,FMath::RoundToInt(255*Alpha));
                        }
                    }
                    if (Pixels[0].A!=0 || Pixels[18*136+68].A<180 || Pixels[18*136+135].A!=0) { return 1; }
                    Texture->Source.Init(136,36,1,1,TSF_BGRA8,reinterpret_cast<const uint8*>(Pixels.GetData()));
                    Texture->CompressionSettings=TC_EditorIcon;
                    Texture->MipGenSettings=TMGS_NoMipmaps;
                    Texture->PostEditChange();
                    FAssetRegistryModule::AssetCreated(Texture);
                    const FString File=FPackageName::LongPackageNameToFilename(Path,FPackageName::GetAssetPackageExtension());
                    if (!UPackage::SavePackage(Package,Texture,RF_Public|RF_Standalone,*File)) { return 1; }
                }
                if (!Texture) { return 1; }
                auto* ApplyBrush=Fn(Draw,UBorder::StaticClass(),TEXT("SetBrushFromTexture"));
                ApplyBrush->FindPinChecked(TEXT("Texture"))->DefaultObject=Texture;
                if (!Connect(Draw,Border->GetCastResultPin(),ApplyBrush->FindPin(Self))
                    || !Connect(Draw,ApplyBrush->FindPin(Then),Next)) { return 1; }
                if (Index==2)
                {
                    if (!Connect(Draw,BrushFlow,ApplyBrush->FindPin(Exec))) { return 1; }
                    break;
                }
                auto* Match=Fn(Draw,UKismetMathLibrary::StaticClass(),TEXT("EqualEqual_IntInt"));
                Match->FindPinChecked(TEXT("B"))->DefaultValue=LexToString(Index);
                auto* Gate=AddNode<UK2Node_IfThenElse>(Draw,4800,Index*180);
                Gate->AllocateDefaultPins();
                if (!Connect(Draw,Style->GetReturnValuePin(),Match->FindPin(TEXT("A")))
                    || !Connect(Draw,Match->GetReturnValuePin(),Gate->GetConditionPin())
                    || !Connect(Draw,BrushFlow,Gate->FindPin(Exec))
                    || !Connect(Draw,Gate->GetThenPin(),ApplyBrush->FindPin(Exec))) { return 1; }
                BrushFlow=Gate->GetElsePin();
            }
        }
        if (bSteady)
        {
            auto** Found = Hud->FunctionGraphs.FindByPredicate([](const auto* G) {
                return G->GetFName() == TEXT("DrawRadarTeam");
            });
            if (!Found) { return 1; }
            auto* Draw = *Found;
            TArray<UK2Node_CallFunction*> Calls;
            Draw->GetNodesOfClass(Calls);
            auto** Point = Calls.FindByPredicate([](const auto* N) {
                return N->FunctionReference.GetMemberName() == TEXT("MakeVector2D");
            });
            if (!Point) { return 1; }
            for (const FName Axis : {FName(TEXT("X")),FName(TEXT("Y"))})
            {
                auto* Pin=(*Point)->FindPinChecked(Axis);
                if (Pin->LinkedTo.Num()!=1) { return 1; }
                auto* Original=Pin->LinkedTo[0];
                Pin->BreakAllPinLinks();
                auto* Round=Fn(Draw,UKismetMathLibrary::StaticClass(),TEXT("Round"));
                auto* ToFloat=Fn(Draw,UKismetMathLibrary::StaticClass(),TEXT("Conv_IntToFloat"));
                auto* Blend=Fn(Draw,UKismetMathLibrary::StaticClass(),TEXT("Lerp"));
                if (!Connect(Draw,Original,Round->FindPin(TEXT("A")))
                    || !Connect(Draw,Round->GetReturnValuePin(),ToFloat->FindPin(TEXT("InInt")))
                    || !Connect(Draw,Original,Blend->FindPin(TEXT("A")))
                    || !Connect(Draw,ToFloat->GetReturnValuePin(),Blend->FindPin(TEXT("B")))
                    || !Connect(Draw,Get(Draw,Range,nullptr,nullptr),Blend->FindPin(TEXT("Alpha")))
                    || !Connect(Draw,Blend->GetReturnValuePin(),Pin)) { return 1; }
            }
        }
        if (bLimit)
        {
            auto** Found = Hud->FunctionGraphs.FindByPredicate([](const auto* G) {
                return G->GetFName() == TEXT("DrawRadarTeam");
            });
            if (!Found) { return 1; }
            auto* Draw = *Found;
            TArray<UK2Node_CallFunction*> Calls;
            Draw->GetNodesOfClass(Calls);
            auto** Modulo = Calls.FindByPredicate([](const auto* N) {
                return N->FunctionReference.GetMemberName() == TEXT("Percent_IntInt");
            });
            if (!Modulo) { return 1; }
            auto* Input = (*Modulo)->FindPinChecked(TEXT("A"));
            if (Input->LinkedTo.Num()!=1) { return 1; }
            auto* Round = CastChecked<UK2Node_CallFunction>(Input->LinkedTo[0]->GetOwningNode());
            auto* AngleInput = Round->FindPinChecked(TEXT("A"));
            if (AngleInput->LinkedTo.Num()!=1) { return 1; }
            auto* Divide = CastChecked<UK2Node_CallFunction>(AngleInput->LinkedTo[0]->GetOwningNode());
            auto* Limit = Fn(Draw,UKismetMathLibrary::StaticClass(),TEXT("FClamp"));
            Limit->FindPinChecked(TEXT("Min"))->DefaultValue=TEXT("1");
            Limit->FindPinChecked(TEXT("Max"))->DefaultValue=TEXT("8");
            auto* Whole = Fn(Draw,UKismetMathLibrary::StaticClass(),TEXT("Round"));
            auto* ToFloat = Fn(Draw,UKismetMathLibrary::StaticClass(),TEXT("Conv_IntToFloat"));
            auto* Width = Fn(Draw,UKismetMathLibrary::StaticClass(),TEXT("Divide_FloatFloat"));
            Width->FindPinChecked(TEXT("A"))->DefaultValue=TEXT("360");
            if (!Connect(Draw,Get(Draw,Range,nullptr,nullptr),Limit->FindPin(TEXT("Value")))
                || !Connect(Draw,Limit->GetReturnValuePin(),Whole->FindPin(TEXT("A")))
                || !Connect(Draw,Whole->GetReturnValuePin(),(*Modulo)->FindPin(TEXT("B")))
                || !Connect(Draw,Whole->GetReturnValuePin(),ToFloat->FindPin(TEXT("InInt")))
                || !Connect(Draw,ToFloat->GetReturnValuePin(),Width->FindPin(TEXT("B")))
                || !Connect(Draw,Width->GetReturnValuePin(),Divide->FindPin(TEXT("B")))) { return 1; }
        }
        for (UBlueprint* BP : {Preferences,Cave,static_cast<UBlueprint*>(Hud),static_cast<UBlueprint*>(Page),Rig})
        {
            FKismetEditorUtilities::CompileBlueprint(BP);
            auto* Pkg = BP->GetOutermost();
            const auto File = FPackageName::LongPackageNameToFilename(Pkg->GetName(),FPackageName::GetAssetPackageExtension());
            if (BP->Status == BS_Error || !UPackage::SavePackage(Pkg,BP,RF_Public | RF_Standalone,*File)) { return 1; }
        }
        return 0;
    }

    if (Params.Contains(TEXT("-AddHostileDistanceBrightness")))
    {
        auto* Hud = LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/EnemyRadarExtended/WBP_EnemyRadar.WBP_EnemyRadar"));
        if (!Hud) { return 1; }
        auto** Found = Hud->FunctionGraphs.FindByPredicate([](const auto* G) { return G->GetFName()==TEXT("DrawRadarTeam"); });
        if (!Found) { return 1; }
        auto* Graph = *Found;
        TArray<UK2Node_CallFunction*> Calls;
        Graph->GetNodesOfClass(Calls);
        const auto Find = [&](FName Name) -> UK2Node_CallFunction*
        {
            auto** Match = Calls.FindByPredicate([&](const auto* N) { return N->FunctionReference.GetMemberName()==Name; });
            return Match ? *Match : nullptr;
        };
        auto* Position = Find(TEXT("SetPosition"));
        auto* Slot = Find(TEXT("SlotAsCanvasSlot"));
        auto* Children = Find(TEXT("GetAllChildren"));
        auto* Delta = Find(TEXT("Subtract_VectorVector"));
        const auto Self = UEdGraphSchema_K2::PN_Self;
        const auto Exec = UEdGraphSchema_K2::PN_Execute;
        const auto Then = UEdGraphSchema_K2::PN_Then;
        if (!Position || !Slot || !Children || !Delta || Position->FindPinChecked(Then)->LinkedTo.Num()) { return 1; }
        auto* Panel = Children->FindPinChecked(Self);
        auto* Dot = Slot->FindPinChecked(TEXT("Widget"));
        if (Panel->LinkedTo.Num()!=1 || Dot->LinkedTo.Num()!=1) { return 1; }
        auto* Hostile = AddNode<UK2Node_VariableGet>(Graph,2850,300);
        Hostile->VariableReference.SetSelfMember(TEXT("HostileDots"));
        Hostile->AllocateDefaultPins();
        const auto Math = [&](FName Name,int32 X,int32 Y) {
            return Call(Graph,UKismetMathLibrary::StaticClass()->FindFunctionByName(Name),X,Y);
        };
        auto* IsHostile = Math(TEXT("EqualEqual_ObjectObject"),3080,200);
        auto* Gate = AddNode<UK2Node_IfThenElse>(Graph,3330,0);
        Gate->AllocateDefaultPins();
        auto* Distance = Math(TEXT("VSizeXY"),2850,500);
        auto* Strength = Math(TEXT("MapRangeClamped"),3120,500);
        Strength->FindPinChecked(TEXT("InRangeA"))->DefaultValue=TEXT("0");
        Strength->FindPinChecked(TEXT("InRangeB"))->DefaultValue=TEXT("1000");
        Strength->FindPinChecked(TEXT("OutRangeA"))->DefaultValue=TEXT("1");
        Strength->FindPinChecked(TEXT("OutRangeB"))->DefaultValue=TEXT("0.4");
        auto* Apply = Call(Graph,UWidget::StaticClass()->FindFunctionByName(TEXT("SetRenderOpacity")),3570,0);
        if (!Connect(Graph,Panel->LinkedTo[0],IsHostile->FindPin(TEXT("A")))
            || !Connect(Graph,Hostile->GetValuePin(),IsHostile->FindPin(TEXT("B")))
            || !Connect(Graph,Position->FindPin(Then),Gate->FindPin(Exec))
            || !Connect(Graph,IsHostile->GetReturnValuePin(),Gate->GetConditionPin())
            || !Connect(Graph,Delta->GetReturnValuePin(),Distance->FindPin(TEXT("A")))
            || !Connect(Graph,Distance->GetReturnValuePin(),Strength->FindPin(TEXT("Value")))
            || !Connect(Graph,Gate->GetThenPin(),Apply->FindPin(Exec))
            || !Connect(Graph,Dot->LinkedTo[0],Apply->FindPin(Self))
            || !Connect(Graph,Strength->GetReturnValuePin(),Apply->FindPin(TEXT("InOpacity")))) { return 1; }
        FKismetEditorUtilities::CompileBlueprint(Hud);
        auto* Package = Hud->GetOutermost();
        const auto File = FPackageName::LongPackageNameToFilename(Package->GetName(),FPackageName::GetAssetPackageExtension());
        return Hud->Status != BS_Error && UPackage::SavePackage(Package,Hud,RF_Public | RF_Standalone,*File) ? 0 : 1;
    }


    if (Params.Contains(TEXT("-ExcludeCaveLeeches")))
    {
        const TCHAR* Path = Params.Contains(TEXT("-Extended"))
            ? TEXT("/Game/EnemyRadarExtended/InitCave.InitCave")
            : TEXT("/Game/EnemyRadar/InitCave.InitCave");
        auto* Cave = LoadObject<UBlueprint>(nullptr,Path);
        auto* Leech = LoadObject<UClass>(nullptr,TEXT("/Script/FSD.CaveLeech"));
        if (!Cave || !Leech || Cave->UbergraphPages.Num()!=1) { return 1; }
        auto* Graph = Cave->UbergraphPages[0];
        TArray<UK2Node_CallFunction*> Calls;
        Graph->GetNodesOfClass(Calls);
        auto** Match = Calls.FindByPredicate([](const auto* N) {
            return N->FunctionReference.GetMemberName()==TEXT("ReadRadarTarget");
        });
        if (!Match) { return 1; }
        auto* Read = *Match;
        auto* Exec = Read->FindPinChecked(UEdGraphSchema_K2::PN_Execute);
        auto* Target = Read->FindPinChecked(TEXT("Target"));
        if (Exec->LinkedTo.Num()!=1 || Target->LinkedTo.Num()!=1) { return 1; }
        auto* Before = Exec->LinkedTo[0];
        auto* Filter = AddNode<UK2Node_DynamicCast>(Graph,Read->NodePosX-220,Read->NodePosY);
        Filter->TargetType = Leech;
        Filter->AllocateDefaultPins();
        Filter->SetPurity(false);
        Exec->BreakAllPinLinks();
        if (!Connect(Graph,Before,Filter->GetExecPin())
            || !Connect(Graph,Target->LinkedTo[0],Filter->GetCastSourcePin())
            || !Connect(Graph,Filter->GetInvalidCastPin(),Exec)
            || Filter->GetValidCastPin()->LinkedTo.Num()!=0) { return 1; }
        FKismetEditorUtilities::CompileBlueprint(Cave);
        auto* Package = Cave->GetOutermost();
        const auto File = FPackageName::LongPackageNameToFilename(Package->GetName(),FPackageName::GetAssetPackageExtension());
        return Cave->Status != BS_Error && UPackage::SavePackage(Package,Cave,RF_Public | RF_Standalone,*File) ? 0 : 1;
    }


    if (Params.Contains(TEXT("-RetryExtendedHudMount")))
    {
        auto* Cave = LoadObject<UBlueprint>(nullptr,TEXT("/Game/EnemyRadarExtended/InitCave.InitCave"));
        if (!Cave || Cave->UbergraphPages.Num()!=1) { return 1; }
        auto* Graph = Cave->UbergraphPages[0];
        const FName Then = UEdGraphSchema_K2::PN_Then;
        const FName Exec = UEdGraphSchema_K2::PN_Execute;
        TArray<UK2Node_CallFunction*> Calls;
        Graph->GetNodesOfClass(Calls);
        auto** Timer = Calls.FindByPredicate([](const auto* N) {
            auto* Name = N->FindPin(TEXT("FunctionName"));
            return N->FunctionReference.GetMemberName()==TEXT("K2_SetTimer")
                && Name && Name->DefaultValue==TEXT("RefreshRadarTargets");
        });
        TArray<UK2Node_CustomEvent*> Events;
        Graph->GetNodesOfClass(Events);
        auto** Refresh = Events.FindByPredicate([](const auto* N) {
            return N->CustomFunctionName==TEXT("RefreshRadarTargets");
        });
        if (!Timer || !Refresh) { return 1; }
        auto* Startup = (*Timer)->FindPinChecked(Then);
        auto* Tick = (*Refresh)->FindPinChecked(Then);
        if (Startup->LinkedTo.Num()!=1 || Tick->LinkedTo.Num()!=1) { return 1; }
        auto* Mount = Startup->LinkedTo[0];
        auto* Scan = Tick->LinkedTo[0];
        auto* ControllerGuard = Cast<UK2Node_IfThenElse>(Mount->GetOwningNode());
        if (!ControllerGuard || ControllerGuard->GetElsePin()->LinkedTo.Num()) { return 1; }

        auto* Hud = AddNode<UK2Node_VariableGet>(Graph,-310,1050);
        Hud->VariableReference.SetSelfMember(TEXT("RadarHudWidget"));
        Hud->AllocateDefaultPins();
        auto* Mounted = Call(Graph,UUserWidget::StaticClass()->FindFunctionByName(TEXT("IsInViewport")),-90,1050);
        auto* Valid = Call(Graph,UKismetSystemLibrary::StaticClass()->FindFunctionByName(TEXT("IsValid")),-300,1180);
        auto* HasWidget = AddNode<UK2Node_IfThenElse>(Graph,20,880);
        auto* InViewport = AddNode<UK2Node_IfThenElse>(Graph,220,880);
        HasWidget->AllocateDefaultPins();
        InViewport->AllocateDefaultPins();
        Startup->BreakAllPinLinks();
        Tick->BreakAllPinLinks();
        if (!Connect(Graph,Hud->GetValuePin(),Valid->FindPin(TEXT("Object")))
            || !Connect(Graph,Hud->GetValuePin(),Mounted->FindPin(UEdGraphSchema_K2::PN_Self))
            || !Connect(Graph,Tick,HasWidget->FindPin(Exec))
            || !Connect(Graph,Valid->GetReturnValuePin(),HasWidget->GetConditionPin())
            || !Connect(Graph,HasWidget->GetThenPin(),InViewport->FindPin(Exec))
            || !Connect(Graph,Mounted->GetReturnValuePin(),InViewport->GetConditionPin())
            || !Connect(Graph,HasWidget->GetElsePin(),Mount)
            || !Connect(Graph,InViewport->GetElsePin(),Mount)
            || !Connect(Graph,InViewport->GetThenPin(),Scan)) { return 1; }
        FKismetEditorUtilities::CompileBlueprint(Cave);
        auto* Package = Cave->GetOutermost();
        const auto File = FPackageName::LongPackageNameToFilename(Package->GetName(),FPackageName::GetAssetPackageExtension());
        return Cave->Status != BS_Error && UPackage::SavePackage(Package,Cave,RF_Public | RF_Standalone,*File) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-UseExtendedLandingFlag")))
    {
        auto* Cave = LoadObject<UBlueprint>(nullptr,TEXT("/Game/EnemyRadarExtended/InitCave.InitCave"));
        auto* Transport = LoadObject<UClass>(nullptr,TEXT("/Script/FSD.TeamTransport"));
        auto* HasLanded = Transport ? Transport->FindFunctionByName(TEXT("GetHasLanded")) : nullptr;
        if (!Cave || !HasLanded || Cave->UbergraphPages.Num()!=1) { return 1; }
        auto* Graph = Cave->UbergraphPages[0];
        TArray<UK2Node_VariableGet*> Gets;
        Graph->GetNodesOfClass(Gets);
        auto** Match = Gets.FindByPredicate([](const auto* N) {
            return N->VariableReference.GetMemberName() == TEXT("TransportState");
        });
        if (!Match) { return 1; }
        auto* State = *Match;
        auto* Object = State->FindPin(UEdGraphSchema_K2::PN_Self);
        if (!Object || Object->LinkedTo.Num()!=1 || State->GetValuePin()->LinkedTo.Num()!=1) { return 1; }
        auto* Equality = Cast<UK2Node_EnumEquality>(State->GetValuePin()->LinkedTo[0]->GetOwningNode());
        if (!Equality || Equality->FindPinChecked(UEdGraphSchema_K2::PN_ReturnValue)->LinkedTo.Num()!=1) { return 1; }
        auto* Condition = Equality->FindPinChecked(UEdGraphSchema_K2::PN_ReturnValue)->LinkedTo[0];
        auto* Check = Call(Graph,HasLanded,State->NodePosX,State->NodePosY);
        Equality->BreakAllNodeLinks();
        if (!Connect(Graph,Object->LinkedTo[0],Check->FindPin(UEdGraphSchema_K2::PN_Self))
            || !Connect(Graph,Check->GetReturnValuePin(),Condition)) { return 1; }
        Graph->RemoveNode(Equality);
        State->BreakAllNodeLinks();
        Graph->RemoveNode(State);
        FKismetEditorUtilities::CompileBlueprint(Cave);
        auto* Package = Cave->GetOutermost();
        const auto File = FPackageName::LongPackageNameToFilename(Package->GetName(),FPackageName::GetAssetPackageExtension());
        return Cave->Status != BS_Error && UPackage::SavePackage(Package,Cave,RF_Public | RF_Standalone,*File) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-AddExtendedRange")))
    {
        auto* Page = LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/EnemyRadar/WBP_RadarSettings.WBP_RadarSettings"));
        auto* Hud = LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/EnemyRadar/WBP_EnemyRadar.WBP_EnemyRadar"));
        auto* Cave = LoadObject<UBlueprint>(nullptr,TEXT("/Game/EnemyRadar/InitCave.InitCave"));
        auto* Preferences = LoadObject<UBlueprint>(nullptr,TEXT("/Game/EnemyRadar/BP_RadarPreferences.BP_RadarPreferences"));
        auto* Rig = LoadObject<UBlueprint>(nullptr,TEXT("/Game/EnemyRadar/InitSpacerig.InitSpacerig"));
        auto* Macros = LoadObject<UBlueprint>(nullptr,TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
        if (!Page || !Hud || !Cave || !Preferences || !Rig || !Macros) { return 1; }
        const FName Range(TEXT("RadarRangeMetres"));
        const FName Exec = UEdGraphSchema_K2::PN_Execute;
        const FName Then = UEdGraphSchema_K2::PN_Then;
        const FName Self = UEdGraphSchema_K2::PN_Self;
        FEdGraphPinType Float;
        Float.PinCategory = UEdGraphSchema_K2::PC_Float;
        for (UBlueprint* BP : {Cave,static_cast<UBlueprint*>(Hud),Preferences})
        {
            if (!FBlueprintEditorUtils::AddMemberVariable(BP,Range,Float,TEXT("10.0"))) { return 1; }
            FKismetEditorUtilities::CompileBlueprint(BP);
            if (BP->Status == BS_Error) { return 1; }
        }
        const auto Fn = [](UEdGraph* G,UClass* Class,FName Name)
        {
            return Call(G,Class->FindFunctionByName(Name),0,0);
        };
        const auto Get = [&](UEdGraph* G,FName Name,UClass* Owner,UEdGraphPin* Object) -> UEdGraphPin*
        {
            auto* N = AddNode<UK2Node_VariableGet>(G,0,0);
            if (Owner) { N->VariableReference.SetExternalMember(Name,Owner); }
            else { N->VariableReference.SetSelfMember(Name); }
            N->AllocateDefaultPins();
            return (!Object || Connect(G,Object,N->FindPin(Self))) ? N->GetValuePin() : nullptr;
        };
        const auto Set = [&](UEdGraph* G,UClass* Owner,UEdGraphPin* Object,UEdGraphPin* Before,UEdGraphPin* Value) -> UEdGraphPin*
        {
            auto* N = AddNode<UK2Node_VariableSet>(G,0,0);
            N->VariableReference.SetExternalMember(Range,Owner);
            N->AllocateDefaultPins();
            return Connect(G,Object,N->FindPin(Self)) && Connect(G,Before,N->FindPin(Exec))
                && Connect(G,Value,N->FindPin(Range)) ? N->FindPin(Then) : nullptr;
        };
        const auto Math = [&](UEdGraph* G,FName Op,UEdGraphPin* Value,const TCHAR* Constant,bool bConstantFirst)
            -> UEdGraphPin*
        {
            auto* N = Fn(G,UKismetMathLibrary::StaticClass(),Op);
            N->FindPinChecked(bConstantFirst ? TEXT("A") : TEXT("B"))->DefaultValue = Constant;
            return Connect(G,Value,N->FindPin(bConstantFirst ? TEXT("B") : TEXT("A"))) ? N->GetReturnValuePin() : nullptr;
        };
        int32 Thresholds = 0;
        int32 ProjectionAxes = 0;
        for (UBlueprint* BP : {Cave,static_cast<UBlueprint*>(Hud)})
        {
            TArray<UEdGraph*> Graphs;
            BP->GetAllGraphs(Graphs);
            for (auto* G : Graphs)
            {
                TArray<UK2Node_CallFunction*> Calls;
                G->GetNodesOfClass(Calls);
                for (auto* N : Calls)
                {
                    auto* B = N->FindPin(TEXT("B"));
                    if (!B || B->LinkedTo.Num()) { continue; }
                    const FName Name = N->FunctionReference.GetMemberName();
                    const float Constant = FCString::Atof(*B->DefaultValue);
                    if (BP == Cave && Name == TEXT("LessEqual_FloatFloat") && Constant == 1000.0f)
                    {
                        if (!Connect(G,Math(G,TEXT("Multiply_FloatFloat"),Get(G,Range,nullptr,nullptr),TEXT("100"),false),B)) { return 1; }
                        ++Thresholds;
                    }
                    if (BP == Hud && Name == TEXT("Multiply_FloatFloat") && FMath::IsNearlyEqual(FMath::Abs(Constant),0.072f))
                    {
                        if (!Connect(G,Math(G,TEXT("Divide_FloatFloat"),Get(G,Range,nullptr,nullptr),
                            Constant > 0 ? TEXT("0.72") : TEXT("-0.72"),true),B)) { return 1; }
                        ++ProjectionAxes;
                    }
                }
            }
        }
        if (Thresholds != 1 || ProjectionAxes != 2) { return 1; }

        auto* Root = CastChecked<UCanvasPanel>(Page->WidgetTree->RootWidget);
        float Y = 16;
        for (auto* Child : Root->GetAllChildren())
        {
            auto* Slot = CastChecked<UCanvasPanelSlot>(Child->Slot);
            Y = FMath::Max(Y,Slot->GetPosition().Y + 46);
        }
        auto* Label = Page->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(),TEXT("RadarRangeLabel"));
        Label->SetText(FText::FromString(TEXT("Horizontal range (m)")));
        auto Font = Label->Font;
        Font.Size = 21;
        Label->SetFont(Font);
        auto* LabelSlot = Root->AddChildToCanvas(Label);
        LabelSlot->SetPosition(FVector2D(16,Y));
        LabelSlot->SetSize(FVector2D(310,34));
        auto* Spin = Page->WidgetTree->ConstructWidget<USpinBox>(USpinBox::StaticClass(),Range);
        Spin->bIsVariable = true;
        Spin->SetMinValue(10); Spin->SetMinSliderValue(10);
        Spin->SetMaxValue(25); Spin->SetMaxSliderValue(25);
        Spin->SetDelta(1); Spin->SetValue(10);
        auto* SpinSlot = Root->AddChildToCanvas(Spin);
        SpinSlot->SetPosition(FVector2D(354,Y));
        SpinSlot->SetSize(FVector2D(150,34));
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Page);
        FKismetEditorUtilities::CompileBlueprint(Page);
        if (Page->Status == BS_Error) { return 1; }

        UEdGraph* Macro = nullptr;
        for (auto* G : Macros->MacroGraphs)
        {
            if (G->GetFName() == TEXT("ForEachLoop")) { Macro = G; }
        }
        if (!Macro) { return 1; }
        auto* G = Page->UbergraphPages[0];
        auto* Apply = AddNode<UK2Node_CustomEvent>(G,0,10600);
        Apply->CustomFunctionName = TEXT("ApplyExtendedRange");
        Apply->AllocateDefaultPins();
        auto* Value = Apply->CreateUserDefinedPin(TEXT("NewRange"),Float,EGPD_Output);
        auto* Clamp = Fn(G,UKismetMathLibrary::StaticClass(),TEXT("FClamp"));
        Clamp->FindPinChecked(TEXT("Min"))->DefaultValue = TEXT("10");
        Clamp->FindPinChecked(TEXT("Max"))->DefaultValue = TEXT("25");
        if (!Connect(G,Value,Clamp->FindPin(TEXT("Value")))) { return 1; }
        auto* Flow = Apply->FindPin(Then);
        for (UBlueprint* BP : {Cave,static_cast<UBlueprint*>(Hud)})
        {
            const bool bCave = BP == Cave;
            auto* Find = Fn(G,bCave ? UGameplayStatics::StaticClass() : UWidgetBlueprintLibrary::StaticClass(),
                bCave ? TEXT("GetAllActorsOfClass") : TEXT("GetAllWidgetsOfClass"));
            Find->FindPinChecked(bCave ? TEXT("ActorClass") : TEXT("WidgetClass"))->DefaultObject = BP->GeneratedClass;
            auto* Loop = AddNode<UK2Node_MacroInstance>(G,0,0);
            Loop->SetMacroGraph(Macro);
            Loop->AllocateDefaultPins();
            auto* Cast = AddNode<UK2Node_DynamicCast>(G,0,0);
            Cast->TargetType = BP->GeneratedClass;
            Cast->AllocateDefaultPins();
            Cast->SetPurity(false);
            if (!Connect(G,Flow,Find->FindPin(Exec))
                || !Connect(G,Find->FindPin(Then),Loop->FindPin(TEXT("Exec")))
                || !Connect(G,Find->FindPin(bCave ? TEXT("OutActors") : TEXT("FoundWidgets")),Loop->FindPin(TEXT("Array")))
                || !Connect(G,Loop->FindPin(TEXT("Array Element")),Cast->GetCastSourcePin())
                || !Connect(G,Loop->FindPin(TEXT("LoopBody")),Cast->GetExecPin())
                || !Set(G,BP->GeneratedClass,Cast->GetCastResultPin(),Cast->GetValidCastPin(),Clamp->GetReturnValuePin())) { return 1; }
            Flow = Loop->FindPin(TEXT("Completed"));
        }
        FKismetEditorUtilities::CompileBlueprint(Page);
        if (Page->Status == BS_Error) { return 1; }
        auto* Control = FindFProperty<FObjectProperty>(Page->GeneratedClass,Range);
        if (!Control) { return 1; }
        for (const FName Delegate : {FName(TEXT("OnValueChanged")),FName(TEXT("OnValueCommitted")),FName(TEXT("OnEndSliderMovement"))})
        {
            auto* Event = AddNode<UK2Node_ComponentBoundEvent>(G,0,0);
            Event->InitializeComponentBoundEventParams(Control,FindFProperty<FMulticastDelegateProperty>(USpinBox::StaticClass(),Delegate));
            Event->AllocateDefaultPins();
            const bool bLive = Delegate == TEXT("OnValueChanged");
            auto* CallApply = Fn(G,Page->GeneratedClass,bLive ? TEXT("ApplyExtendedRange") : TEXT("SaveRadarPreferences"));
            if (!Connect(G,Event->FindPin(Then),CallApply->FindPin(Exec))
                || (bLive && !Connect(G,Event->FindPin(TEXT("InValue")),CallApply->FindPin(TEXT("NewRange"))))) { return 1; }
        }
        int32 PersistenceGraphs = 0;
        for (auto* Graph : Page->FunctionGraphs)
        {
            const bool bSave = Graph->GetFName() == TEXT("SaveRadarPreferences");
            if (!bSave && Graph->GetFName() != TEXT("RestoreRadarPreferences")) { continue; }
            TArray<UK2Node_DynamicCast*> Casts;
            Graph->GetNodesOfClass(Casts);
            TArray<UK2Node_CallFunction*> Calls;
            Graph->GetNodesOfClass(Calls);
            if (Casts.Num() != 1) { return 1; }
            for (auto* N : Calls)
            {
                const FName Name = N->FunctionReference.GetMemberName();
                if (Name == TEXT("SaveGameToSlot") || Name == TEXT("LoadGameFromSlot"))
                {
                    N->FindPinChecked(TEXT("SlotName"))->DefaultValue = TEXT("EnemyRadarExtendedPreferences");
                }
            }
            auto* Data = Casts[0]->GetCastResultPin();
            auto* Before = Casts[0]->GetValidCastPin();
            const auto Next = Before->LinkedTo;
            Before->BreakAllPinLinks();
            auto* SpinValue = Get(Graph,Range,nullptr,nullptr);
            if (bSave)
            {
                auto* Read = Fn(Graph,USpinBox::StaticClass(),TEXT("GetValue"));
                if (!Connect(Graph,SpinValue,Read->FindPin(Self))) { return 1; }
                Before = Set(Graph,Preferences->GeneratedClass,Data,Before,Read->GetReturnValuePin());
            }
            else
            {
                auto* Saved = Get(Graph,Range,Preferences->GeneratedClass,Data);
                auto* Update = Fn(Graph,USpinBox::StaticClass(),TEXT("SetValue"));
                auto* ApplySaved = Fn(Graph,Page->GeneratedClass,TEXT("ApplyExtendedRange"));
                if (!Connect(Graph,Before,Update->FindPin(Exec))
                    || !Connect(Graph,SpinValue,Update->FindPin(Self))
                    || !Connect(Graph,Saved,Update->FindPin(TEXT("NewValue")))
                    || !Connect(Graph,Update->FindPin(Then),ApplySaved->FindPin(Exec))
                    || !Connect(Graph,Saved,ApplySaved->FindPin(TEXT("NewRange")))) { return 1; }
                Before = ApplySaved->FindPin(Then);
            }
            for (auto* Pin : Next) { if (!Connect(Graph,Before,Pin)) { return 1; } }
            ++PersistenceGraphs;
        }
        if (PersistenceGraphs != 2) { return 1; }
        for (UBlueprint* BP : {static_cast<UBlueprint*>(Page),Rig})
        {
            TArray<UEdGraph*> Graphs;
            BP->GetAllGraphs(Graphs);
            for (auto* Graph : Graphs)
            {
                TArray<UK2Node_FunctionResult*> Results;
                Graph->GetNodesOfClass(Results);
                for (auto* Result : Results)
                {
                    for (const FName Name : {FName(TEXT("PageName")),FName(TEXT("ModName"))})
                    {
                        if (auto* Pin = Result->FindPin(Name))
                        {
                            Pin->DefaultTextValue = FText::FromString(TEXT("Enemy Radar Extended"));
                        }
                    }
                }
            }
        }
        for (UBlueprint* BP : {Preferences,Cave,static_cast<UBlueprint*>(Hud),static_cast<UBlueprint*>(Page),Rig})
        {
            FKismetEditorUtilities::CompileBlueprint(BP);
            auto* Pkg = BP->GetOutermost();
            const auto File = FPackageName::LongPackageNameToFilename(Pkg->GetName(),FPackageName::GetAssetPackageExtension());
            if (BP->Status == BS_Error || !UPackage::SavePackage(Pkg,BP,RF_Public | RF_Standalone,*File)) { return 1; }
        }
        return 0;
    }

    if (Params.Contains(TEXT("-UseHorizontalRadarRange")))
    {
        auto* Cave = LoadObject<UBlueprint>(nullptr,TEXT("/Game/EnemyRadar/InitCave.InitCave"));
        if (!Cave || Cave->UbergraphPages.Num() != 1) { return 1; }
        auto* Graph = Cave->UbergraphPages[0];
        TArray<UK2Node_CallFunction*> Calls;
        Graph->GetNodesOfClass(Calls);
        auto** Match = Calls.FindByPredicate([](const auto* Node)
        {
            return Node->FunctionReference.GetMemberName() == TEXT("GetDistanceTo");
        });
        if (!Match) { return 1; }
        auto* Old = *Match;
        auto* Distance = Call(Graph,AActor::StaticClass()->FindFunctionByName(TEXT("GetHorizontalDistanceTo")),
            Old->NodePosX,Old->NodePosY);
        for (auto* Pin : Old->Pins)
        {
            const auto Links = Pin->LinkedTo;
            Pin->BreakAllPinLinks();
            for (auto* Link : Links)
            {
                if (!Connect(Graph,Distance->FindPin(Pin->PinName),Link)) { return 1; }
            }
        }
        Graph->RemoveNode(Old);
        FKismetEditorUtilities::CompileBlueprint(Cave);
        if (Cave->Status == BS_Error) { return 1; }
        auto* Package = Cave->GetOutermost();
        const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(),FPackageName::GetAssetPackageExtension());
        return UPackage::SavePackage(Package,Cave,RF_Public | RF_Standalone,*File) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-TestRadarPreferences")))
    {
        const bool bWrite = Params.Contains(TEXT("-WritePreferences"));
        const TCHAR* Slot = TEXT("EnemyRadarPreferences");
        auto* Page = LoadObject<UClass>(nullptr,TEXT("/Game/EnemyRadar/WBP_RadarSettings.WBP_RadarSettings_C"));
        const bool bExists = UGameplayStatics::DoesSaveGameExist(Slot,0);
        if (!Page || bWrite == bExists) { return 1; }
        auto* World = UWorld::CreateWorld(EWorldType::Game,false);
        auto* Widget = NewObject<UUserWidget>(World,Page);
        if (!Widget->Initialize()) { return 1; }
        auto* Action = Page->FindFunctionByName(TEXT("RestoreRadarPreferences"));
        if (!Action) { return 1; }
        if (!bWrite) { Widget->ProcessEvent(Action,nullptr); }
        struct FSample {FName Name; float Value;};
        const FSample Samples[] = {
            {TEXT("PositionX"),39},{TEXT("PositionY"),70},{TEXT("RefreshRate"),24},
            {TEXT("RadarOpacityInput"),31},{TEXT("RadarSize"),140},{TEXT("MarkerSize"),170},{TEXT("MarkerOpacity"),55}
        };
        for (const auto& Sample : Samples)
        {
            auto* Spin = CastChecked<USpinBox>(Widget->GetWidgetFromName(Sample.Name));
            if (bWrite) { Spin->SetValue(Sample.Value); }
            if (!FMath::IsNearlyEqual(Spin->GetValue(),Sample.Value)) { return 1; }
        }
        for (const FName Name : {FName(TEXT("ShowTeam")),FName(TEXT("ShowBorder"))})
        {
            auto* Box = CastChecked<UCheckBox>(Widget->GetWidgetFromName(Name));
            if (bWrite) { Box->SetIsChecked(false); }
            if (Box->IsChecked()) { return 1; }
        }
        if (bWrite)
        {
            auto* Slider = CastChecked<USpinBox>(Widget->GetWidgetFromName(TEXT("RadarOpacityInput")));
            Slider->OnValueCommitted.Broadcast(31,ETextCommit::OnEnter);
            if (!UGameplayStatics::DoesSaveGameExist(Slot,0)) { return 1; }
            Slider->SetValue(33);
            Slider->OnEndSliderMovement.Broadcast(33);
            Slider->SetValue(31);
            auto* Check = CastChecked<UCheckBox>(Widget->GetWidgetFromName(TEXT("ShowTeam")));
            Check->OnCheckStateChanged.Broadcast(false);
        }
        else if (!UGameplayStatics::DeleteGameInSlot(Slot,0)) { return 1; }
        World->DestroyWorld(false);
        UE_LOG(LogTemp,Display,TEXT("Radar preferences %s: all nine settings"),bWrite ? TEXT("written") : TEXT("restored in fresh process"));
        return 0;
    }

    if (Params.Contains(TEXT("-PersistRadarSettings")))
    {
        auto* Page = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/EnemyRadar/WBP_RadarSettings.WBP_RadarSettings"));
        auto* Cave = LoadObject<UBlueprint>(nullptr, TEXT("/Game/EnemyRadar/InitCave.InitCave"));
        const FString SavePath(TEXT("/Game/EnemyRadar/BP_RadarPreferences"));
        if (!Page || !Cave || FPackageName::DoesPackageExist(SavePath)) { return 1; }
        auto* Package = CreatePackage(*SavePath);
        auto* Preferences = FKismetEditorUtilities::CreateBlueprint(USaveGame::StaticClass(), Package,
            TEXT("BP_RadarPreferences"), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
        if (!Preferences) { return 1; }
        FAssetRegistryModule::AssetCreated(Preferences);
        struct FOption { FName Name; const TCHAR* Default; bool bToggle; };
        const FOption Options[] = {
            {TEXT("PositionX"),TEXT("48.5"),false}, {TEXT("PositionY"),TEXT("62.5"),false},
            {TEXT("RefreshRate"),TEXT("60"),false}, {TEXT("RadarOpacityInput"),TEXT("100"),false},
            {TEXT("RadarSize"),TEXT("100"),false}, {TEXT("MarkerSize"),TEXT("100"),false},
            {TEXT("MarkerOpacity"),TEXT("100"),false}, {TEXT("ShowTeam"),TEXT("true"),true},
            {TEXT("ShowBorder"),TEXT("true"),true}
        };
        const auto Type = [](bool bToggle)
        {
            FEdGraphPinType Pin;
            Pin.PinCategory = bToggle ? UEdGraphSchema_K2::PC_Boolean : UEdGraphSchema_K2::PC_Float;
            return Pin;
        };
        const auto SavedName = [](FName Name) { return FName(*(FString(TEXT("Saved")) + Name.ToString())); };
        for (const auto& Option : Options)
        {
            if (!FBlueprintEditorUtils::AddMemberVariable(Preferences,SavedName(Option.Name),Type(Option.bToggle),Option.Default)) { return 1; }
        }
        FKismetEditorUtilities::CompileBlueprint(Preferences);
        if (Preferences->Status == BS_Error) { return 1; }

        const FName Exec = UEdGraphSchema_K2::PN_Execute;
        const FName Then = UEdGraphSchema_K2::PN_Then;
        const FName Self = UEdGraphSchema_K2::PN_Self;
        const auto Fn = [](UEdGraph* G,UClass* C,FName Name,int32 X,int32 Y)
        {
            auto* Function = C->FindFunctionByName(Name);
            check(Function);
            return Call(G,Function,X,Y);
        };
        const auto Get = [&](UEdGraph* G,FName Name,UClass* Owner,UEdGraphPin* Object,int32 X,int32 Y)
            -> UEdGraphPin*
        {
            auto* Node = AddNode<UK2Node_VariableGet>(G,X,Y);
            if (Owner) { Node->VariableReference.SetExternalMember(Name,Owner); }
            else { Node->VariableReference.SetSelfMember(Name); }
            Node->AllocateDefaultPins();
            if (Object && !Connect(G,Object,Node->FindPin(Self))) { return nullptr; }
            return Node->GetValuePin();
        };
        const auto CastData = [&](UEdGraph* G,UK2Node_CallFunction* Source)
        {
            auto* Cast = AddNode<UK2Node_DynamicCast>(G,500,0);
            Cast->TargetType = Preferences->GeneratedClass;
            Cast->AllocateDefaultPins();
            Cast->SetPurity(false);
            return Connect(G,Source->FindPin(Then),Cast->GetExecPin())
                && Connect(G,Source->GetReturnValuePin(),Cast->GetCastSourcePin()) ? Cast : nullptr;
        };
        const auto NewFunction = [&](FName Name)
        {
            auto* G = FBlueprintEditorUtils::CreateNewGraph(Page,Name,UEdGraph::StaticClass(),UEdGraphSchema_K2::StaticClass());
            FBlueprintEditorUtils::AddFunctionGraph<UClass>(Page,G,true,nullptr);
            return G;
        };
        const auto StartOf = [&](UEdGraph* G)
        {
            TArray<UK2Node_FunctionEntry*> Entry;
            G->GetNodesOfClass(Entry);
            return Entry.Num() == 1 ? Entry[0]->FindPin(Then) : nullptr;
        };
        const TCHAR* Slot = TEXT("EnemyRadarPreferences");
        auto* Events = Page->UbergraphPages[0];
        TArray<UK2Node_ComponentBoundEvent*> Existing;
        Events->GetNodesOfClass(Existing);
        auto* OpacityControl = Page->WidgetTree->FindWidget(TEXT("Opacity"));
        if (!OpacityControl || !OpacityControl->Rename(TEXT("RadarOpacityInput"),Page->WidgetTree)) { return 1; }
        for (auto* Event : Existing)
        {
            if (Event->ComponentPropertyName == TEXT("Opacity")) { Event->ComponentPropertyName = TEXT("RadarOpacityInput"); }
        }
        for (const auto& Option : Options)
        {
            auto** Found = Existing.FindByPredicate([&](const auto* Event){return Event->ComponentPropertyName == Option.Name;});
            if (!Found) { return 1; }
            auto* Changed = *Found;
            const FName Value = Option.bToggle ? TEXT("bIsChecked") : TEXT("InValue");
            auto* Apply = AddNode<UK2Node_CustomEvent>(Events,-300,Changed->NodePosY+65);
            Apply->CustomFunctionName = FName(*(FString(TEXT("ApplyRadar"))+Option.Name.ToString()));
            Apply->AllocateDefaultPins();
            auto* Input = Apply->CreateUserDefinedPin(Value,Type(Option.bToggle),EGPD_Output);
            for (auto* OldPin : {Changed->FindPinChecked(Then),Changed->FindPinChecked(Value)})
            {
                const auto Targets = OldPin->LinkedTo;
                OldPin->BreakAllPinLinks();
                for (auto* Target : Targets)
                {
                    if (!Connect(Events,OldPin->PinName == Then ? Apply->FindPin(Then) : Input,Target)) { return 1; }
                }
            }
        }
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Page);
        FKismetEditorUtilities::CompileBlueprint(Page);
        if (Page->Status == BS_Error) { return 1; }

        auto* Save = NewFunction(TEXT("SaveRadarPreferences"));
        auto* Create = Fn(Save,UGameplayStatics::StaticClass(),TEXT("CreateSaveGameObject"),250,0);
        auto* ClassPin = Create->FindPinChecked(TEXT("SaveGameClass"));
        ClassPin->DefaultObject = Preferences->GeneratedClass;
        Create->PinDefaultValueChanged(ClassPin);
        auto* NewData = CastData(Save,Create);
        if (!NewData || !Connect(Save,StartOf(Save),Create->FindPin(Exec))) { return 1; }
        auto* SaveFlow = NewData->GetValidCastPin();
        auto* Load = NewFunction(TEXT("RestoreRadarPreferences"));
        auto* Read = Fn(Load,UGameplayStatics::StaticClass(),TEXT("LoadGameFromSlot"),250,0);
        Read->FindPinChecked(TEXT("SlotName"))->DefaultValue = Slot;
        auto* OldData = CastData(Load,Read);
        if (!OldData || !Connect(Load,StartOf(Load),Read->FindPin(Exec))) { return 1; }
        auto* LoadFlow = OldData->GetValidCastPin();

        for (int32 I = 0; I < UE_ARRAY_COUNT(Options); ++I)
        {
            const auto& Option = Options[I];
            const int32 X = 750 + I * 420;
            auto* ControlClass = Option.bToggle ? UCheckBox::StaticClass() : USpinBox::StaticClass();
            auto* Control = Get(Save,Option.Name,nullptr,nullptr,X,200);
            auto* Getter = Fn(Save,ControlClass,Option.bToggle ? TEXT("IsChecked") : TEXT("GetValue"),X+150,200);
            auto* Set = AddNode<UK2Node_VariableSet>(Save,X,0);
            Set->VariableReference.SetExternalMember(SavedName(Option.Name),Preferences->GeneratedClass);
            Set->AllocateDefaultPins();
            if (!Connect(Save,Control,Getter->FindPin(Self))
                || !Connect(Save,SaveFlow,Set->FindPin(Exec))
                || !Connect(Save,NewData->GetCastResultPin(),Set->FindPin(Self))
                || !Connect(Save,Getter->GetReturnValuePin(),Set->FindPin(SavedName(Option.Name)))) { return 1; }
            SaveFlow = Set->FindPin(Then);
            auto* ReadValue = Get(Load,SavedName(Option.Name),Preferences->GeneratedClass,OldData->GetCastResultPin(),X,200);
            auto* Restore = Fn(Load,ControlClass,Option.bToggle ? TEXT("SetIsChecked") : TEXT("SetValue"),X,0);
            if (!Connect(Load,LoadFlow,Restore->FindPin(Exec))
                || !Connect(Load,Get(Load,Option.Name,nullptr,nullptr,X,360),Restore->FindPin(Self))
                || !Connect(Load,ReadValue,Restore->FindPin(Option.bToggle ? TEXT("InIsChecked") : TEXT("NewValue")))) { return 1; }
            LoadFlow = Restore->FindPin(Then);
        }
        for (int32 I = 0; I < UE_ARRAY_COUNT(Options); ++I)
        {
            const auto& Option = Options[I];
            const int32 X = 4650 + I * 350;
            const FName Name(*(FString(TEXT("ApplyRadar"))+Option.Name.ToString()));
            auto* Apply = Fn(Load,Page->GeneratedClass,Name,X,0);
            auto* Value = Get(Load,SavedName(Option.Name),Preferences->GeneratedClass,OldData->GetCastResultPin(),X,200);
            if (!Connect(Load,LoadFlow,Apply->FindPin(Exec))
                || !Connect(Load,Value,Apply->FindPin(Option.bToggle ? TEXT("bIsChecked") : TEXT("InValue")))) { return 1; }
            LoadFlow = Apply->FindPin(Then);
        }
        auto* Store = Fn(Save,UGameplayStatics::StaticClass(),TEXT("SaveGameToSlot"),4650,0);
        Store->FindPinChecked(TEXT("SlotName"))->DefaultValue = Slot;
        if (!Connect(Save,SaveFlow,Store->FindPin(Exec))
            || !Connect(Save,NewData->GetCastResultPin(),Store->FindPin(TEXT("SaveGameObject")))) { return 1; }
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Page);
        FKismetEditorUtilities::CompileBlueprint(Page);
        if (Page->Status == BS_Error) { return 1; }

        for (int32 I = 0; I < UE_ARRAY_COUNT(Options); ++I)
        {
            const auto& Option = Options[I];
            const FName Value = Option.bToggle ? TEXT("bIsChecked") : TEXT("InValue");
            const FName ApplyName(*(FString(TEXT("ApplyRadar"))+Option.Name.ToString()));
            auto* Changed = *Existing.FindByPredicate([&](const auto* Event){return Event->ComponentPropertyName == Option.Name;});
            auto* Apply = Fn(Events,Page->GeneratedClass,ApplyName,230,Changed->NodePosY);
            if (!Connect(Events,Changed->FindPin(Then),Apply->FindPin(Exec))
                || !Connect(Events,Changed->FindPin(Value),Apply->FindPin(Value))) { return 1; }
            if (Option.bToggle)
            {
                auto* SaveNow = Fn(Events,Page->GeneratedClass,TEXT("SaveRadarPreferences"),460,Changed->NodePosY);
                if (!Connect(Events,Apply->FindPin(Then),SaveNow->FindPin(Exec))) { return 1; }
                continue;
            }
            auto* Control = FindFProperty<FObjectProperty>(Page->GeneratedClass,Option.Name);
            if (!Control) { return 1; }
            for (const FName DelegateName : {FName(TEXT("OnValueCommitted")),FName(TEXT("OnEndSliderMovement"))})
            {
                auto* Delegate = FindFProperty<FMulticastDelegateProperty>(USpinBox::StaticClass(),DelegateName);
                if (!Delegate) { return 1; }
                const int32 Y = 6500 + I*400 + (DelegateName == TEXT("OnValueCommitted") ? 0 : 150);
                auto* Commit = AddNode<UK2Node_ComponentBoundEvent>(Events,0,Y);
                Commit->InitializeComponentBoundEventParams(Control,Delegate);
                Commit->AllocateDefaultPins();
                auto* SaveNow = Fn(Events,Page->GeneratedClass,TEXT("SaveRadarPreferences"),250,Y);
                if (!Connect(Events,Commit->FindPin(Then),SaveNow->FindPin(Exec))) { return 1; }
            }
        }

        auto* Initialized = AddNode<UK2Node_Event>(Events,0,6200);
        Initialized->EventReference.SetExternalMember(TEXT("OnInitialized"),UUserWidget::StaticClass());
        Initialized->bOverrideFunction = true;
        Initialized->AllocateDefaultPins();
        auto* Restore = Fn(Events,Page->GeneratedClass,TEXT("RestoreRadarPreferences"),260,6200);
        if (!Connect(Events,Initialized->FindPin(Then),Restore->FindPin(Exec))) { return 1; }
        FKismetEditorUtilities::CompileBlueprint(Page);
        if (Page->Status == BS_Error) { return 1; }

        // Restore for a new mission HUD even if the player never opens Mod Hub.
        auto* Mission = Cave->UbergraphPages[0];
        TArray<UK2Node_CallFunction*> Calls;
        Mission->GetNodesOfClass(Calls);
        auto** Add = Calls.FindByPredicate([](const auto* Node){return Node->FunctionReference.GetMemberName() == TEXT("AddToViewport");});
        auto** Hud = Calls.FindByPredicate([](const auto* Node)
        {
            auto* WidgetType = Node->FindPin(TEXT("WidgetType"));
            return Node->FunctionReference.GetMemberName() == TEXT("Create") && WidgetType
                && WidgetType->DefaultObject && WidgetType->DefaultObject->GetFName() == TEXT("WBP_EnemyRadar_C");
        });
        if (!Add || !Hud) { return 1; }
        auto* Owner = (*Hud)->FindPinChecked(TEXT("OwningPlayer"));
        if (Owner->LinkedTo.Num()!=1) { return 1; }
        auto* RestorePage = Fn(Mission,UWidgetBlueprintLibrary::StaticClass(),TEXT("Create"),(*Add)->NodePosX+330,(*Add)->NodePosY);
        RestorePage->FindPinChecked(TEXT("WidgetType"))->DefaultObject = Page->GeneratedClass;
        auto* Added = (*Add)->FindPinChecked(Then);
        const auto Next = Added->LinkedTo;
        Added->BreakAllPinLinks();
        if (!Connect(Mission,Added,RestorePage->FindPin(Exec))
            || !Connect(Mission,Owner->LinkedTo[0],RestorePage->FindPin(TEXT("OwningPlayer")))) { return 1; }
        for (auto* Target : Next)
        {
            if (!Connect(Mission,RestorePage->FindPin(Then),Target)) { return 1; }
        }
        FKismetEditorUtilities::CompileBlueprint(Cave);
        if (Cave->Status == BS_Error) { return 1; }
        for (UBlueprint* Asset : {Preferences,static_cast<UBlueprint*>(Page),Cave})
        {
            auto* Outer = Asset->GetOutermost();
            const FString File = FPackageName::LongPackageNameToFilename(Outer->GetName(),FPackageName::GetAssetPackageExtension());
            if (!UPackage::SavePackage(Outer,Asset,RF_Public | RF_Standalone,*File)) { return 1; }
        }
        return 0;
    }

    if (Params.Contains(TEXT("-ExtendRadarSettings")))
    {
        auto* Page = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/EnemyRadar/WBP_RadarSettings.WBP_RadarSettings"));
        auto* Hud = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/EnemyRadar/WBP_EnemyRadar.WBP_EnemyRadar"));
        auto* Cave = LoadObject<UBlueprint>(nullptr, TEXT("/Game/EnemyRadar/InitCave.InitCave"));
        auto* Standard = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
        auto* Circle = LoadObject<UTexture2D>(nullptr, TEXT("/Game/EnemyRadar/T_RadarCircle.T_RadarCircle"));
        if (!Page || !Hud || !Cave || !Standard || !Circle) { return 1; }
        auto* Root = Cast<UCanvasPanel>(Page->WidgetTree->RootWidget);
        auto* Panel = Cast<UCanvasPanel>(Hud->WidgetTree->FindWidget(TEXT("RadarPanel")));
        auto* Backdrop = Cast<UBorder>(Hud->WidgetTree->FindWidget(TEXT("Backdrop")));
        if (!Root || !Panel || !Backdrop || Root->GetChildrenCount() != 8 || Panel->GetChildIndex(Backdrop) == INDEX_NONE) { return 1; }
        UEdGraph* ForEach = nullptr;
        for (auto* Macro : Standard->MacroGraphs)
        {
            if (Macro->GetFName() == TEXT("ForEachLoop")) { ForEach = Macro; break; }
        }
        if (!ForEach) { return 1; }
        const auto MakeTexture = [](const TCHAR* Name, TFunctionRef<FColor(float,float)> Pixel)
        {
            const FString Path = FString(TEXT("/Game/EnemyRadar/")) + Name;
            auto* Package = CreatePackage(*Path);
            auto* Texture = NewObject<UTexture2D>(Package, FName(Name), RF_Public | RF_Standalone);
            constexpr int32 Size = 256;
            TArray<FColor> Pixels;
            Pixels.Reserve(Size * Size);
            for (int32 Y = 0; Y < Size; ++Y)
            {
                for (int32 X = 0; X < Size; ++X)
                {
                    Pixels.Add(Pixel(X - 127.5f, 127.5f - Y));
                }
            }
            Texture->Source.Init(Size, Size, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels.GetData()));
            Texture->CompressionSettings = TC_EditorIcon;
            Texture->MipGenSettings = TMGS_NoMipmaps;
            Texture->PostEditChange();
            FAssetRegistryModule::AssetCreated(Texture);
            const FString File = FPackageName::LongPackageNameToFilename(Path, FPackageName::GetAssetPackageExtension());
            return UPackage::SavePackage(Package, Texture, RF_Public | RF_Standalone, *File) ? Texture : nullptr;
        };
        auto* Fill = MakeTexture(TEXT("T_RadarFill"), [](float X, float Y)
        {
            const float D = FMath::Sqrt(X*X + Y*Y);
            FColor C = Y > 0 && Y >= FMath::Abs(X) ? FColor(39,75,83,163) : FColor(15,29,36,206);
            C.A = FMath::RoundToInt(C.A * FMath::Clamp(126.0f - D, 0.0f, 1.0f));
            return C;
        });
        auto* Rim = MakeTexture(TEXT("T_RadarRim"), [](float X, float Y)
        {
            const float D = FMath::Sqrt(X*X + Y*Y);
            return FColor(76,130,136,FMath::RoundToInt(205 * FMath::Clamp(FMath::Min(D - 123.0f,126.0f - D),0.0f,1.0f)));
        });
        if (!Fill || !Rim) { return 1; }
        Backdrop->SetBrushFromTexture(Fill);
        const auto AddBorder = [&](UCanvasPanel* Parent, FName Name, UTexture2D* Texture, FVector2D Position, float Size)
        {
            auto* Widget = Hud->WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), Name);
            Widget->SetBrushFromTexture(Texture);
            Widget->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
            Widget->SetVisibility(ESlateVisibility::HitTestInvisible);
            auto* Slot = Parent->AddChildToCanvas(Widget);
            Slot->SetPosition(Position);
            Slot->SetSize(FVector2D(Size, Size));
            return Widget;
        };
        AddBorder(Panel, TEXT("RadarOutline"), Rim, FVector2D(8,24),152);
        for (const TCHAR* Name : {TEXT("RadarPanel"),TEXT("RadarOutline"),TEXT("Backdrop"),TEXT("HostileDots"),TEXT("FriendlyDots"),TEXT("PlayerDot")})
        {
            Hud->WidgetTree->FindWidget(FName(Name))->bIsVariable = true;
        }
        // Scale around the actual circle center within the canvas slot.
        Panel->SetRenderTransformPivot(FVector2D(0.5f,100.0f/188.0f));
        for (const TCHAR* Layer : {TEXT("HostileDots"),TEXT("FriendlyDots")})
        {
            auto* Dots = CastChecked<UCanvasPanel>(Hud->WidgetTree->FindWidget(FName(Layer)));
            for (auto* Dot : Dots->GetAllChildren()) { Dot->SetRenderTransformPivot(FVector2D(0.5f,0.5f)); }
        }

        const FName Then = UEdGraphSchema_K2::PN_Then;
        const FName Exec = UEdGraphSchema_K2::PN_Execute;
        const FName Self = UEdGraphSchema_K2::PN_Self;
        const auto Fn = [](UEdGraph* Graph, UClass* Class, FName Name, int32 X, int32 Y)
        {
            auto* Function = Class->FindFunctionByName(Name);
            check(Function);
            return Call(Graph, Function, X, Y);
        };
        const auto LoopFor = [&](UEdGraph* Graph,int32 X,int32 Y)
        {
            auto* Loop = AddNode<UK2Node_MacroInstance>(Graph,X,Y);
            Loop->SetMacroGraph(ForEach);
            Loop->AllocateDefaultPins();
            return Loop;
        };
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Hud);
        FKismetEditorUtilities::CompileBlueprint(Hud);
        if (Hud->Status == BS_Error) { return 1; }
        const auto GetHudWidget = [&](UEdGraph* G, FName Name, int32 X, int32 Y)
        {
            auto* Get = AddNode<UK2Node_VariableGet>(G,X,Y);
            Get->VariableReference.SetExternalMember(Name,Hud->GeneratedClass);
            Get->AllocateDefaultPins();
            return Get;
        };
        struct FSetting {const TCHAR* Name; const TCHAR* Label; float Min; float Max; float Default; const TCHAR* Layer;};
        const FSetting Settings[] = {
            {TEXT("RadarSize"),TEXT("Radar size (%)"),50,200,100,TEXT("RadarPanel")},
            {TEXT("MarkerSize"),TEXT("Marker size (%)"),40,300,100,nullptr},
            {TEXT("MarkerOpacity"),TEXT("Marker opacity (%)"),0,100,100,nullptr},
            {TEXT("ShowTeam"),TEXT("Show teammates"),0,0,1,TEXT("FriendlyDots")},
            {TEXT("ShowBorder"),TEXT("Show border"),0,0,1,TEXT("RadarOutline")},
            {TEXT("Opacity"),TEXT("Radar opacity (%)"),0,100,100,nullptr},
        };
        CastChecked<UTextBlock>(Page->WidgetTree->FindWidget(TEXT("OpacityLabel")))->SetText(FText::FromString(TEXT("Radar opacity (%)")));
        for (int32 I = 0; I < UE_ARRAY_COUNT(Settings) - 1; ++I)
        {
            const auto& S = Settings[I];
            const float Y = 200 + 46 * I;
            auto* Label = Page->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(),FName(*(FString(S.Name)+TEXT("Label"))));
            Label->SetText(FText::FromString(S.Label));
            auto Font = Label->Font;
            Font.Size = 21;
            Label->SetFont(Font);
            auto* LabelSlot = Root->AddChildToCanvas(Label);
            LabelSlot->SetPosition(FVector2D(16,Y));
            LabelSlot->SetSize(FVector2D(310,34));
            UWidget* Input;
            if (S.Max > 0)
            {
                auto* Spin = Page->WidgetTree->ConstructWidget<USpinBox>(USpinBox::StaticClass(),FName(S.Name));
                Spin->SetMinValue(S.Min);
                Spin->SetMinSliderValue(S.Min);
                Spin->SetMaxValue(S.Max);
                Spin->SetMaxSliderValue(S.Max);
                Spin->SetDelta(1);
                Spin->SetValue(S.Default);
                Input = Spin;
            }
            else
            {
                auto* Check = Page->WidgetTree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass(),FName(S.Name));
                Check->SetIsChecked(true);
                Input = Check;
            }
            Input->bIsVariable = true;
            auto* Slot = Root->AddChildToCanvas(Input);
            Slot->SetPosition(FVector2D(354,Y));
            Slot->SetSize(S.Max > 0 ? FVector2D(150,34) : FVector2D(30,34));
        }
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Page);
        FKismetEditorUtilities::CompileBlueprint(Page);
        if (Page->Status == BS_Error) { return 1; }
        auto* Graph = Page->UbergraphPages[0];
        TArray<UK2Node_ComponentBoundEvent*> OldEvents;
        Graph->GetNodesOfClass(OldEvents);
        for (auto* Event : OldEvents)
        {
            if (Event->ComponentPropertyName == TEXT("Opacity"))
            {
                Event->BreakAllNodeLinks();
                Graph->RemoveNode(Event);
            }
        }
        for (int32 I = 0; I < UE_ARRAY_COUNT(Settings); ++I)
        {
            const auto& S = Settings[I];
            const int32 Y = 2200 + I * 630;
            const bool bToggle = S.Max == 0;
            auto* Input = FindFProperty<FObjectProperty>(Page->GeneratedClass,FName(S.Name));
            auto* Changed = FindFProperty<FMulticastDelegateProperty>(bToggle ? UCheckBox::StaticClass() : USpinBox::StaticClass(),
                bToggle ? TEXT("OnCheckStateChanged") : TEXT("OnValueChanged"));
            if (!Input || !Changed) { return 1; }
            auto* Event = AddNode<UK2Node_ComponentBoundEvent>(Graph,0,Y);
            Event->InitializeComponentBoundEventParams(Input,Changed);
            Event->AllocateDefaultPins();
            auto* FindRadars = Fn(Graph,UWidgetBlueprintLibrary::StaticClass(),TEXT("GetAllWidgetsOfClass"),300,Y);
            FindRadars->FindPinChecked(TEXT("WidgetClass"))->DefaultObject = Hud->GeneratedClass;
            auto* Radars = LoopFor(Graph,590,Y);
            if (!Connect(Graph,Event->FindPin(Then),FindRadars->FindPin(Exec))
                || !Connect(Graph,FindRadars->FindPin(Then),Radars->FindPin(TEXT("Exec")))
                || !Connect(Graph,FindRadars->FindPin(TEXT("FoundWidgets")),Radars->FindPin(TEXT("Array")))) { return 1; }
            UEdGraphPin* Amount = nullptr;
            const bool bScale = I < 2;
            if (!bToggle)
            {
                auto* Ratio = Fn(Graph,UKismetMathLibrary::StaticClass(),TEXT("Divide_FloatFloat"),580,Y+300);
                Ratio->FindPinChecked(TEXT("B"))->DefaultValue = TEXT("100");
                if (!Connect(Graph,Event->FindPin(TEXT("InValue")),Ratio->FindPin(TEXT("A")))) { return 1; }
                Amount = Ratio->GetReturnValuePin();
                if (bScale)
                {
                    auto* Scale = Fn(Graph,UKismetMathLibrary::StaticClass(),TEXT("MakeVector2D"),840,Y+300);
                    if (!Connect(Graph,Amount,Scale->FindPin(TEXT("X"))) || !Connect(Graph,Amount,Scale->FindPin(TEXT("Y")))) { return 1; }
                    Amount = Scale->GetReturnValuePin();
                }
            }
            UEdGraphPin* Start = Radars->FindPin(TEXT("LoopBody"));
            const auto Lookup = [&](const TCHAR* Name,int32 Row)
            {
                auto* Widget = GetHudWidget(Graph,FName(Name),840,Row);
                auto* Cast = AddNode<UK2Node_DynamicCast>(Graph,670,Row);
                Cast->TargetType = Hud->GeneratedClass;
                Cast->AllocateDefaultPins();
                Cast->SetPurity(true);
                return Connect(Graph,Radars->FindPin(TEXT("Array Element")),Cast->GetCastSourcePin())
                    && Connect(Graph,Cast->GetCastResultPin(),Widget->FindPin(Self)) ? Widget->GetValuePin() : nullptr;
            };
            if (bToggle)
            {
                auto* Target = Lookup(S.Layer,Y+160);
                auto* Branch = AddNode<UK2Node_IfThenElse>(Graph,1100,Y);
                Branch->AllocateDefaultPins();
                if (!Connect(Graph,Start,Branch->FindPin(Exec)) || !Connect(Graph,Event->FindPin(TEXT("bIsChecked")),Branch->GetConditionPin())) { return 1; }
                for (const bool bShow : {true,false})
                {
                    auto* Set = Fn(Graph,UWidget::StaticClass(),TEXT("SetVisibility"),1380,Y+(bShow ? 0 : 180));
                    Set->FindPinChecked(TEXT("InVisibility"))->DefaultValue = bShow ? TEXT("HitTestInvisible") : TEXT("Hidden");
                    if (!Connect(Graph,Target,Set->FindPin(Self))
                        || !Connect(Graph,bShow ? Branch->GetThenPin() : Branch->GetElsePin(),Set->FindPin(Exec))) { return 1; }
                }
                continue;
            }
            const TArray<const TCHAR*> Layers = FCString::Strcmp(S.Name,TEXT("Opacity")) == 0 ?
                TArray<const TCHAR*>{TEXT("Backdrop"),TEXT("RadarOutline")} :
                S.Layer ? TArray<const TCHAR*>{S.Layer} :
                TArray<const TCHAR*>{TEXT("HostileDots"),TEXT("FriendlyDots"),TEXT("PlayerDot")};
            for (int32 J = 0; J < Layers.Num(); ++J)
            {
                const int32 Row = Y + J * 165;
                auto* Target = Lookup(Layers[J],Row+120);
                UEdGraphPin* Apply = Start;
                if (bScale && I == 1 && J < 2)
                {
                    auto* Cast = AddNode<UK2Node_DynamicCast>(Graph,1080,Row+120);
                    Cast->TargetType = UPanelWidget::StaticClass();
                    Cast->AllocateDefaultPins();
                    Cast->SetPurity(true);
                    auto* Children = Fn(Graph,UPanelWidget::StaticClass(),TEXT("GetAllChildren"),1310,Row+120);
                    auto* Dots = LoopFor(Graph,1500,Row);
                    if (!Connect(Graph,Target,Cast->GetCastSourcePin())
                        || !Connect(Graph,Cast->GetCastResultPin(),Children->FindPin(Self))
                        || !Connect(Graph,Children->GetReturnValuePin(),Dots->FindPin(TEXT("Array")))
                        || !Connect(Graph,Start,Dots->FindPin(TEXT("Exec")))) { return 1; }
                    Target = Dots->FindPin(TEXT("Array Element"));
                    Apply = Dots->FindPin(TEXT("LoopBody"));
                    Start = Dots->FindPin(TEXT("Completed"));
                }
                auto* Set = Fn(Graph,UWidget::StaticClass(),bScale ? TEXT("SetRenderScale") : TEXT("SetRenderOpacity"),1780,Row);
                if (!Connect(Graph,Apply,Set->FindPin(Exec)) || !Connect(Graph,Target,Set->FindPin(Self))
                    || !Connect(Graph,Amount,Set->FindPin(bScale ? TEXT("Scale") : TEXT("InOpacity")))) { return 1; }
                if (Start == Apply) { Start = Set->FindPin(Then); }
            }
        }
        for (UBlueprint* Blueprint : {static_cast<UBlueprint*>(Hud),static_cast<UBlueprint*>(Page),Cave})
        {
            FKismetEditorUtilities::CompileBlueprint(Blueprint);
            if (Blueprint->Status == BS_Error) { return 1; }
        }
        for (UBlueprint* Blueprint : {static_cast<UBlueprint*>(Hud),static_cast<UBlueprint*>(Page),Cave})
        {
            auto* Package = Blueprint->GetOutermost();
            const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(),FPackageName::GetAssetPackageExtension());
            if (!UPackage::SavePackage(Package,Blueprint,RF_Public | RF_Standalone,*File)) { return 1; }
        }
        return 0;
    }

    if (Params.Contains(TEXT("-RegisterRadarSettingsPage")))
    {
        UClass* Interface = LoadObject<UClass>(nullptr, TEXT("/Game/_ModHub/IHubMod.IHubMod_C"));
        UClass* Page = LoadObject<UClass>(nullptr, TEXT("/Game/EnemyRadar/WBP_RadarSettings.WBP_RadarSettings_C"));
        UBlueprint* Cave = LoadObject<UBlueprint>(nullptr, TEXT("/Game/EnemyRadar/InitCave.InitCave"));
        const FString RigPath = TEXT("/Game/EnemyRadar/InitSpacerig");
        if (!Interface || !Page || !Cave || FPackageName::DoesPackageExist(RigPath)) { return 1; }
        UPackage* RigPackage = CreatePackage(*RigPath);
        UBlueprint* Rig = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), RigPackage,
            TEXT("InitSpacerig"), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
        UFunction* CreateWidget = UWidgetBlueprintLibrary::StaticClass()->FindFunctionByName(TEXT("Create"));
        if (!Rig || !CreateWidget) { return 1; }
        for (UBlueprint* Actor : {Cave, Rig})
        {
            if (!FBlueprintEditorUtils::ImplementNewInterface(Actor, Interface->GetFName())) { return 1; }
            int32 Configured = 0;
            for (const FBPInterfaceDescription& Implemented : Actor->ImplementedInterfaces)
            {
                if (Implemented.Interface != Interface) { continue; }
                for (UEdGraph* Graph : Implemented.Graphs)
                {
                    const bool bInfo = Graph->GetFName() == TEXT("GetModInfo");
                    if (!bInfo && Graph->GetFName() != TEXT("GetModPages")) { continue; }
                    TArray<UK2Node_FunctionResult*> Returns;
                    Graph->GetNodesOfClass(Returns);
                    if (Returns.Num() != 1) { return 1; }
                    UK2Node_FunctionResult* Result = Returns[0];
                    if (bInfo)
                    {
                        Result->FindPinChecked(TEXT("ModName"))->DefaultTextValue = FText::FromString(TEXT("Enemy Radar"));
                        Result->FindPinChecked(TEXT("ModAuthor"))->DefaultTextValue = FText::GetEmpty();
                        Result->FindPinChecked(TEXT("ModVersion"))->DefaultTextValue = FText::FromString(TEXT("Local preview"));
                    }
                    else
                    {
                        UEdGraphPin* Input = Result->FindPinChecked(UEdGraphSchema_K2::PN_Execute);
                        if (Input->LinkedTo.Num() != 1) { return 1; }
                        UEdGraphPin* Start = Input->LinkedTo[0];
                        Input->BreakAllPinLinks();
                        Result->NodePosX = 660;
                        UK2Node_CallFunction* Create = Call(Graph, CreateWidget, 220, 0);
                        Create->FindPinChecked(TEXT("WidgetType"))->DefaultObject = Page;
                        UEdGraphPin* PageList = Result->FindPinChecked(TEXT("HubPages"));
                        UClass* ElementType = Cast<UClass>(PageList->PinType.PinSubCategoryObject.Get());
                        if (!ElementType) { return 1; }
                        UK2Node_DynamicCast* PageCast = AddNode<UK2Node_DynamicCast>(Graph, 440, 280);
                        PageCast->TargetType = ElementType;
                        PageCast->AllocateDefaultPins();
                        PageCast->SetPurity(true);
                        UK2Node_MakeArray* Pages = AddNode<UK2Node_MakeArray>(Graph, 450, 150);
                        Pages->AllocateDefaultPins();
                        if (!Connect(Graph, Start, Create->FindPin(UEdGraphSchema_K2::PN_Execute))
                            || !Connect(Graph, Create->FindPin(UEdGraphSchema_K2::PN_Then), Input)
                            || !Connect(Graph, Pages->GetOutputPin(), Result->FindPin(TEXT("HubPages")))
                            || !Connect(Graph, Create->GetReturnValuePin(), PageCast->GetCastSourcePin())
                            || !Connect(Graph, PageCast->GetCastResultPin(), Pages->FindPin(TEXT("[0]")))) { return 1; }
                    }
                    ++Configured;
                }
            }
            if (Configured != 2) { return 1; }
            FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Actor);
            FKismetEditorUtilities::CompileBlueprint(Actor);
            if (Actor->Status == BS_Error) { return 1; }
        }
        FAssetRegistryModule::AssetCreated(Rig);
        for (UBlueprint* Actor : {Cave, Rig})
        {
            UPackage* Package = Actor->GetOutermost();
            const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
            if (!UPackage::SavePackage(Package, Actor, RF_Public | RF_Standalone, *Filename)) { return 1; }
        }
        return 0;
    }

    if (Params.Contains(TEXT("-BindRadarPositionAndRefresh")))
    {
        UWidgetBlueprint* Page = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/EnemyRadar/WBP_RadarSettings.WBP_RadarSettings"));
        UWidgetBlueprint* Radar = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/EnemyRadar/WBP_EnemyRadar.WBP_EnemyRadar"));
        UClass* Cave = LoadObject<UClass>(nullptr, TEXT("/Game/EnemyRadar/InitCave.InitCave_C"));
        UBlueprint* Macros = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
        if (!Page || !Radar || !Radar->WidgetTree || !Cave || !Macros || Page->UbergraphPages.Num() != 1) { return 1; }
        UWidget* Panel = Radar->WidgetTree->FindWidget(TEXT("RadarPanel"));
        if (!Panel) { return 1; }
        Panel->bIsVariable = true;
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Radar);
        FKismetEditorUtilities::CompileBlueprint(Radar);
        if (Radar->Status == BS_Error) { return 1; }
        UEdGraph* ForEach = nullptr;
        for (UEdGraph* Macro : Macros->MacroGraphs)
        {
            if (Macro && Macro->GetFName() == TEXT("ForEachLoop")) { ForEach = Macro; break; }
        }
        auto* Changed = FindFProperty<FMulticastDelegateProperty>(USpinBox::StaticClass(), TEXT("OnValueChanged"));
        if (!ForEach || !Changed) { return 1; }

        UEdGraph* Graph = Page->UbergraphPages[0];
        const auto* Schema = CastChecked<UEdGraphSchema_K2>(Graph->GetSchema());
        const FName Then = UEdGraphSchema_K2::PN_Then;
        const FName Exec = UEdGraphSchema_K2::PN_Execute;
        const FName Self = UEdGraphSchema_K2::PN_Self;
        auto Fn = [&](UClass* Class, const TCHAR* Name, int32 X, int32 Y)
        {
            return Call(Graph, Class->FindFunctionByName(FName(Name)), X, Y);
        };
        auto Get = [&](FName Name, UClass* Owner, int32 X, int32 Y)
        {
            auto* Node = AddNode<UK2Node_VariableGet>(Graph, X, Y);
            if (Owner) { Node->VariableReference.SetExternalMember(Name, Owner); }
            else { Node->VariableReference.SetSelfMember(Name); }
            Node->AllocateDefaultPins();
            return Node;
        };
        auto Event = [&](FName Name, int32 Y) -> UK2Node_ComponentBoundEvent*
        {
            auto* Property = FindFProperty<FObjectProperty>(Page->GeneratedClass, Name);
            if (!Property) { return nullptr; }
            auto* Node = AddNode<UK2Node_ComponentBoundEvent>(Graph, 0, Y);
            Node->InitializeComponentBoundEventParams(Property, Changed);
            Node->AllocateDefaultPins();
            return Node;
        };
        auto Loop = [&](UK2Node_CallFunction* Find, FName Output, int32 Y) -> UK2Node_MacroInstance*
        {
            auto* Node = AddNode<UK2Node_MacroInstance>(Graph, 560, Y);
            Node->SetMacroGraph(ForEach);
            Node->AllocateDefaultPins();
            return Connect(Graph, Find->FindPin(Then), Schema->FindExecutionPin(*Node, EGPD_Input))
                && Connect(Graph, Find->FindPin(Output), Node->FindPin(TEXT("Array"))) ? Node : nullptr;
        };
        auto* XChanged = Event(TEXT("PositionX"), 700);
        auto* YChanged = Event(TEXT("PositionY"), 840);
        auto* RateChanged = Event(TEXT("RefreshRate"), 1480);
        if (!XChanged || !YChanged || !RateChanged) { return 1; }
        auto* FindRadar = Fn(UWidgetBlueprintLibrary::StaticClass(), TEXT("GetAllWidgetsOfClass"), 280, 700);
        FindRadar->FindPinChecked(TEXT("WidgetClass"))->DefaultObject = Radar->GeneratedClass;
        auto* Radars = Loop(FindRadar, TEXT("FoundWidgets"), 700);
        auto* CastRadar = AddNode<UK2Node_DynamicCast>(Graph, 840, 880);
        CastRadar->TargetType = Radar->GeneratedClass;
        CastRadar->AllocateDefaultPins();
        CastRadar->SetPurity(true);
        auto* PanelGet = Get(TEXT("RadarPanel"), Radar->GeneratedClass, 1080, 880);
        auto* AsSlot = Fn(UWidgetLayoutLibrary::StaticClass(), TEXT("SlotAsCanvasSlot"), 1280, 880);
        auto* AnchorPoint = Fn(UKismetMathLibrary::StaticClass(), TEXT("MakeVector2D"), 1080, 1100);
        auto* Anchors = AddNode<UK2Node_MakeStruct>(Graph, 1280, 1100);
        Anchors->StructType = FAnchors::StaticStruct();
        Anchors->AllocateDefaultPins();
        auto* Move = Fn(UCanvasPanelSlot::StaticClass(), TEXT("SetAnchors"), 1530, 700);
        if (!Radars || !Connect(Graph, XChanged->FindPin(Then), FindRadar->FindPin(Exec))
            || !Connect(Graph, YChanged->FindPin(Then), FindRadar->FindPin(Exec))
            || !Connect(Graph, Radars->FindPin(TEXT("Array Element")), CastRadar->GetCastSourcePin())
            || !Connect(Graph, CastRadar->GetCastResultPin(), PanelGet->FindPin(Self))
            || !Connect(Graph, PanelGet->GetValuePin(), AsSlot->FindPin(TEXT("Widget")))
            || !Connect(Graph, AsSlot->GetReturnValuePin(), Move->FindPin(Self))
            || !Connect(Graph, AnchorPoint->GetReturnValuePin(), Anchors->FindPin(TEXT("Minimum")))
            || !Connect(Graph, AnchorPoint->GetReturnValuePin(), Anchors->FindPin(TEXT("Maximum")))
            || !Connect(Graph, Anchors->FindPin(FAnchors::StaticStruct()->GetFName()), Move->FindPin(TEXT("InAnchors")))
            || !Connect(Graph, Radars->FindPin(TEXT("LoopBody")), Move->FindPin(Exec))) { return 1; }
        for (const bool bX : {true, false})
        {
            const int32 Y = bX ? 1030 : 1220;
            auto* Input = Get(bX ? TEXT("PositionX") : TEXT("PositionY"), nullptr, 360, Y);
            auto* Value = Fn(USpinBox::StaticClass(), TEXT("GetValue"), 560, Y);
            auto* Normalized = Fn(UKismetMathLibrary::StaticClass(), TEXT("Divide_FloatFloat"), 810, Y);
            Normalized->FindPinChecked(TEXT("B"))->DefaultValue = TEXT("100.0");
            if (!Connect(Graph, Input->GetValuePin(), Value->FindPin(Self))
                || !Connect(Graph, Value->GetReturnValuePin(), Normalized->FindPin(TEXT("A")))
                || !Connect(Graph, Normalized->GetReturnValuePin(), AnchorPoint->FindPin(bX ? TEXT("X") : TEXT("Y")))) { return 1; }
        }

        auto* FindCave = Fn(UGameplayStatics::StaticClass(), TEXT("GetAllActorsOfClass"), 280, 1480);
        FindCave->FindPinChecked(TEXT("ActorClass"))->DefaultObject = Cave;
        auto* Caves = Loop(FindCave, TEXT("OutActors"), 1480);
        auto* Interval = Fn(UKismetMathLibrary::StaticClass(), TEXT("Divide_FloatFloat"), 560, 1680);
        Interval->FindPinChecked(TEXT("A"))->DefaultValue = TEXT("1.0");
        auto* Timer = Fn(UKismetSystemLibrary::StaticClass(), TEXT("K2_SetTimer"), 840, 1480);
        Timer->FindPinChecked(TEXT("FunctionName"))->DefaultValue = TEXT("RefreshRadarTargets");
        Timer->FindPinChecked(TEXT("bLooping"))->DefaultValue = TEXT("true");
        if (!Caves || !Connect(Graph, RateChanged->FindPin(Then), FindCave->FindPin(Exec))
            || !Connect(Graph, Caves->FindPin(TEXT("LoopBody")), Timer->FindPin(Exec))
            || !Connect(Graph, Caves->FindPin(TEXT("Array Element")), Timer->FindPin(TEXT("Object")))
            || !Connect(Graph, RateChanged->FindPin(TEXT("InValue")), Interval->FindPin(TEXT("B")))
            || !Connect(Graph, Interval->GetReturnValuePin(), Timer->FindPin(TEXT("Time")))) { return 1; }

        FKismetEditorUtilities::CompileBlueprint(Page);
        if (Page->Status == BS_Error) { return 1; }
        for (UBlueprint* Blueprint : {static_cast<UBlueprint*>(Radar), static_cast<UBlueprint*>(Page)})
        {
            UPackage* Package = Blueprint->GetOutermost();
            const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
            if (!UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Filename)) { return 1; }
        }
        return 0;
    }

    if (Params.Contains(TEXT("-BindRadarOpacity")))
    {
        UWidgetBlueprint* Page = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/EnemyRadar/WBP_RadarSettings.WBP_RadarSettings"));
        UClass* Radar = LoadObject<UClass>(nullptr, TEXT("/Game/EnemyRadarExtended/WBP_EnemyRadar.WBP_EnemyRadar_C"));
        UBlueprint* Macros = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
        if (!Page || !Radar || !Macros || Page->UbergraphPages.Num() != 1) { return 1; }
        UEdGraph* ForEach = nullptr;
        for (UEdGraph* Macro : Macros->MacroGraphs)
        {
            if (Macro && Macro->GetFName() == TEXT("ForEachLoop")) { ForEach = Macro; break; }
        }
        FObjectProperty* Input = FindFProperty<FObjectProperty>(Page->GeneratedClass, TEXT("Opacity"));
        FMulticastDelegateProperty* Changed = FindFProperty<FMulticastDelegateProperty>(USpinBox::StaticClass(), TEXT("OnValueChanged"));
        if (!Input || !Changed || !ForEach) { return 1; }

        UEdGraph* Graph = Page->UbergraphPages[0];
        UK2Node_ComponentBoundEvent* Event = AddNode<UK2Node_ComponentBoundEvent>(Graph, 0, 260);
        Event->InitializeComponentBoundEventParams(Input, Changed);
        Event->AllocateDefaultPins();
        UK2Node_CallFunction* Find = Call(Graph,
            UWidgetBlueprintLibrary::StaticClass()->FindFunctionByName(TEXT("GetAllWidgetsOfClass")), 250, 260);
        Find->FindPinChecked(TEXT("WidgetClass"))->DefaultObject = Radar;
        Find->FindPinChecked(TEXT("TopLevelOnly"))->DefaultValue = TEXT("true");
        UK2Node_MacroInstance* Loop = AddNode<UK2Node_MacroInstance>(Graph, 520, 260);
        Loop->SetMacroGraph(ForEach);
        Loop->AllocateDefaultPins();
        UK2Node_CallFunction* Fraction = Call(Graph,
            UKismetMathLibrary::StaticClass()->FindFunctionByName(TEXT("Divide_FloatFloat")), 520, 445);
        Fraction->FindPinChecked(TEXT("B"))->DefaultValue = TEXT("100.0");
        UK2Node_CallFunction* Apply = Call(Graph, UWidget::StaticClass()->FindFunctionByName(TEXT("SetRenderOpacity")), 830, 260);
        if (!Connect(Graph, Event->FindPin(UEdGraphSchema_K2::PN_Then), Find->FindPin(UEdGraphSchema_K2::PN_Execute))
            || !Connect(Graph, Find->FindPin(UEdGraphSchema_K2::PN_Then), CastChecked<UEdGraphSchema_K2>(Graph->GetSchema())->FindExecutionPin(*Loop, EGPD_Input))
            || !Connect(Graph, Find->FindPin(TEXT("FoundWidgets")), Loop->FindPin(TEXT("Array")))
            || !Connect(Graph, Loop->FindPin(TEXT("LoopBody")), Apply->FindPin(UEdGraphSchema_K2::PN_Execute))
            || !Connect(Graph, Loop->FindPin(TEXT("Array Element")), Apply->FindPin(UEdGraphSchema_K2::PN_Self))
            || !Connect(Graph, Event->FindPin(TEXT("InValue")), Fraction->FindPin(TEXT("A")))
            || !Connect(Graph, Fraction->GetReturnValuePin(), Apply->FindPin(TEXT("InOpacity")))) { return 1; }
        FKismetEditorUtilities::CompileBlueprint(Page);
        if (Page->Status == BS_Error) { return 1; }
        UPackage* Package = Page->GetOutermost();
        const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        return UPackage::SavePackage(Package, Page, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-LayoutRadarSettingsPage")))
    {
        UWidgetBlueprint* Page = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/EnemyRadar/WBP_RadarSettings.WBP_RadarSettings"));
        if (!Page || !Page->WidgetTree) { return 1; }
        for (const TCHAR* Name : {TEXT("PositionX"), TEXT("PositionY"), TEXT("RefreshRate"), TEXT("Opacity")})
        {
            UTextBlock* Label = Cast<UTextBlock>(Page->WidgetTree->FindWidget(FName(*(FString(Name) + TEXT("Label")))));
            UWidget* Input = Page->WidgetTree->FindWidget(FName(Name));
            UCanvasPanelSlot* LabelSlot = Label ? Cast<UCanvasPanelSlot>(Label->Slot) : nullptr;
            UCanvasPanelSlot* InputSlot = Input ? Cast<UCanvasPanelSlot>(Input->Slot) : nullptr;
            if (!LabelSlot || !InputSlot) { return 1; }
            FSlateFontInfo Font = Label->Font;
            Font.Size = 21;
            Label->SetFont(Font);
            LabelSlot->SetSize(FVector2D(310, 34));
            FVector2D Position = InputSlot->GetPosition();
            Position.X = 354;
            InputSlot->SetPosition(Position);
        }
        FKismetEditorUtilities::CompileBlueprint(Page);
        if (Page->Status == BS_Error) { return 1; }
        UPackage* Package = Page->GetOutermost();
        const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        return UPackage::SavePackage(Package, Page, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-CreateRadarSettingsPage")))
    {
        const FString Path = TEXT("/Game/EnemyRadar/WBP_RadarSettings");
        if (FPackageName::DoesPackageExist(Path)) { return 1; }
        UClass* Interface = LoadObject<UClass>(nullptr, TEXT("/Game/_ModHub/IHubPageWidget.IHubPageWidget_C"));
        if (!Interface) { return 1; }
        UPackage* Package = CreatePackage(*Path);
        UWidgetBlueprint* Page = Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(
            UUserWidget::StaticClass(), Package, TEXT("WBP_RadarSettings"), BPTYPE_Normal,
            UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
        if (!Page || !Page->WidgetTree || !FBlueprintEditorUtils::ImplementNewInterface(Page, Interface->GetFName())) { return 1; }
        UCanvasPanel* Root = Page->WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Settings"));
        Page->WidgetTree->RootWidget = Root;
        struct FSetting { const TCHAR* Name; const TCHAR* Label; float Minimum; float Maximum; float Value; float Step; };
        const FSetting Settings[] = {
            {TEXT("PositionX"), TEXT("Horizontal position (%)"), 5, 95, 48.5f, 0.5f},
            {TEXT("PositionY"), TEXT("Vertical position (%)"), 8, 92, 62.5f, 0.5f},
            {TEXT("RefreshRate"), TEXT("Refresh rate (Hz)"), 1, 60, 60, 1},
            {TEXT("Opacity"), TEXT("Opacity (%)"), 0, 100, 100, 1},
        };
        float Y = 16.0f;
        for (const FSetting& Setting : Settings)
        {
            UTextBlock* Label = Page->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), FName(*(FString(Setting.Name) + TEXT("Label"))));
            Label->SetText(FText::FromString(Setting.Label));
            FSlateFontInfo Font = Label->Font;
            Font.Size = 21;
            Label->SetFont(Font);
            UCanvasPanelSlot* LabelSlot = Root->AddChildToCanvas(Label);
            LabelSlot->SetPosition(FVector2D(16, Y));
            LabelSlot->SetSize(FVector2D(310, 34));
            USpinBox* Input = Page->WidgetTree->ConstructWidget<USpinBox>(USpinBox::StaticClass(), FName(Setting.Name));
            Input->bIsVariable = true;
            Input->SetMinValue(Setting.Minimum);
            Input->SetMaxValue(Setting.Maximum);
            Input->SetMinSliderValue(Setting.Minimum);
            Input->SetMaxSliderValue(Setting.Maximum);
            Input->SetDelta(Setting.Step);
            Input->SetValue(Setting.Value);
            UCanvasPanelSlot* InputSlot = Root->AddChildToCanvas(Input);
            InputSlot->SetPosition(FVector2D(354, Y));
            InputSlot->SetSize(FVector2D(150, 34));
            Y += 46.0f;
        }
        bool bPageInfo = false;
        for (const FBPInterfaceDescription& Implemented : Page->ImplementedInterfaces)
        {
            if (Implemented.Interface != Interface) { continue; }
            for (UEdGraph* Graph : Implemented.Graphs)
            {
                if (Graph->GetFName() != TEXT("GetPageInfo")) { continue; }
                TArray<UK2Node_FunctionResult*> Returns;
                Graph->GetNodesOfClass(Returns);
                if (Returns.Num() != 1) { return 1; }
                UEdGraphPin* Name = Returns[0]->FindPin(TEXT("PageName"));
                if (!Name) { return 1; }
                Name->DefaultTextValue = FText::FromString(TEXT("Enemy Radar"));
                bPageInfo = true;
            }
        }
        if (!bPageInfo) { return 1; }
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Page);
        FKismetEditorUtilities::CompileBlueprint(Page);
        if (Page->Status == BS_Error) { return 1; }
        FAssetRegistryModule::AssetCreated(Page);
        const FString Filename = FPackageName::LongPackageNameToFilename(Path, FPackageName::GetAssetPackageExtension());
        return UPackage::SavePackage(Package, Page, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-InspectRadarModHub")))
    {
        for (const TCHAR* Name : {TEXT("IHubMod"), TEXT("IHubPageWidget")})
        {
            const FString Path = FString::Printf(TEXT("/Game/_ModHub/%s.%s_C"), Name, Name);
            UClass* Interface = LoadObject<UClass>(nullptr, *Path);
            if (!Interface || !Interface->HasAnyClassFlags(CLASS_Interface)) { return 1; }
            for (TFieldIterator<UFunction> Function(Interface, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
            {
                UE_LOG(LogTemp, Display, TEXT("RadarHub interface %s.%s"), Name, *Function->GetName());
                for (TFieldIterator<FProperty> Param(*Function); Param && Param->HasAnyPropertyFlags(CPF_Parm); ++Param)
                {
                    UE_LOG(LogTemp, Display, TEXT("RadarHub pin %s %s"), *Param->GetName(), *Param->GetCPPType());
                }
            }
        }
        return 0;
    }

    auto LayoutDiagnostics = [](UWidgetBlueprint* Hud)
    {
        const TCHAR* Names[] = {TEXT("ScanCaption"), TEXT("DiagnosticScan"), TEXT("HostileCaption"), TEXT("DiagnosticHostile")};
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Names); ++Index)
        {
            UTextBlock* Text = Cast<UTextBlock>(Hud->WidgetTree->FindWidget(FName(Names[Index])));
            UCanvasPanelSlot* Slot = Text ? Cast<UCanvasPanelSlot>(Text->Slot) : nullptr;
            if (!Slot) { return false; }
            const bool bValue = Index % 2 != 0;
            Slot->SetPosition(FVector2D(bValue ? 68 : 12, Index < 2 ? 182 : 210));
            Slot->SetSize(FVector2D(bValue ? 88 : 52, 26));
            FSlateFontInfo Font = Text->Font;
            Font.Size = 14;
            Text->SetFont(Font);
        }
        UWidget* Panel = Hud->WidgetTree->FindWidget(TEXT("RadarPanel"));
        UCanvasPanelSlot* PanelSlot = Panel ? Cast<UCanvasPanelSlot>(Panel->Slot) : nullptr;
        if (!PanelSlot) { return false; }
        PanelSlot->SetSize(FVector2D(168, 240));
        return true;
    };
    if (Params.Contains(TEXT("-LayoutRadarDiagnostics")))
    {
        UWidgetBlueprint* Hud = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/EnemyRadar/WBP_EnemyRadar.WBP_EnemyRadar"));
        if (!Hud || !Hud->WidgetTree || !LayoutDiagnostics(Hud)) { return 1; }
        FKismetEditorUtilities::CompileBlueprint(Hud);
        if (Hud->Status == BS_Error) { return 1; }
        UPackage* Package = Hud->GetOutermost();
        const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        return UPackage::SavePackage(Package, Hud, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-AddRadarDiagnostics")))
    {
        UBlueprint* Init = LoadObject<UBlueprint>(nullptr, TEXT("/Game/EnemyRadar/InitCave.InitCave"));
        UWidgetBlueprint* Hud = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/EnemyRadar/WBP_EnemyRadar.WBP_EnemyRadar"));
        if (!Init || Init->UbergraphPages.Num() != 1 || !Hud || !Hud->WidgetTree) { return 1; }
        UCanvasPanel* Panel = Cast<UCanvasPanel>(Hud->WidgetTree->FindWidget(TEXT("RadarPanel")));
        if (!Panel || Hud->WidgetTree->FindWidget(TEXT("DiagnosticScan"))) { return 1; }
        for (const FName Name : {FName(TEXT("DiagnosticScan")), FName(TEXT("DiagnosticHostile"))})
        {
            const bool bScan = Name == TEXT("DiagnosticScan");
            UTextBlock* Caption = Hud->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), bScan ? TEXT("ScanCaption") : TEXT("HostileCaption"));
            Caption->SetText(FText::FromString(bScan ? TEXT("Scan") : TEXT("Red")));
            Panel->AddChildToCanvas(Caption);
                    UTextBlock* Label = Hud->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
            Label->bIsVariable = true;
            Label->SetText(FText::FromString(TEXT("-")));
            Panel->AddChildToCanvas(Label);
                }
        if (!LayoutDiagnostics(Hud)) { return 1; }
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Hud);
        FKismetEditorUtilities::CompileBlueprint(Hud);
        if (Hud->Status == BS_Error) { return 1; }

        UEdGraph* Graph = Init->UbergraphPages[0];
        TArray<UK2Node_CallFunction*> Calls;
        Graph->GetNodesOfClass(Calls);
        UK2Node_CallFunction* Scan = nullptr;
        UK2Node_CallFunction* LastDraw = nullptr;
        for (UK2Node_CallFunction* Node : Calls)
        {
            const FName Name = Node->FunctionReference.GetMemberName();
            if (Name == TEXT("ScanNearbyEnemies")) { Scan = Node; }
            if (Name == TEXT("DrawRadarTeam") && Node->FindPinChecked(UEdGraphSchema_K2::PN_Then)->LinkedTo.Num() == 0) { LastDraw = Node; }
        }
        if (!Scan || !LastDraw) { return 1; }
        UEdGraphPin* Exec = LastDraw->FindPinChecked(UEdGraphSchema_K2::PN_Then);
        UEdGraphPin* Widget = LastDraw->FindPinChecked(UEdGraphSchema_K2::PN_Self);
        if (Widget->LinkedTo.Num() != 1) { return 1; }
        Widget = Widget->LinkedTo[0];
        UK2Node_VariableGet* Hostiles = AddNode<UK2Node_VariableGet>(Graph, 2250, 1900);
        Hostiles->VariableReference.SetSelfMember(TEXT("HostileRadarTargets"));
        Hostiles->AllocateDefaultPins();
        UFunction* ToText = UKismetTextLibrary::StaticClass()->FindFunctionByName(TEXT("Conv_IntToText"));
        UFunction* SetText = UTextBlock::StaticClass()->FindFunctionByName(TEXT("SetText"));
        if (!ToText || !SetText) { return 1; }
        for (const FName Name : {FName(TEXT("DiagnosticScan")), FName(TEXT("DiagnosticHostile"))})
        {
            const bool bScan = Name == TEXT("DiagnosticScan");
            const int32 X = bScan ? 2540 : 3070;
            UK2Node_VariableGet* Label = AddNode<UK2Node_VariableGet>(Graph, X, 1770);
            Label->VariableReference.SetExternalMember(Name, Hud->GeneratedClass);
            Label->AllocateDefaultPins();
            UK2Node_CallArrayFunction* Length = AddNode<UK2Node_CallArrayFunction>(Graph, X, 1930);
            Length->SetFromFunction(UKismetArrayLibrary::StaticClass()->FindFunctionByName(TEXT("Array_Length")));
            Length->AllocateDefaultPins();
            UK2Node_CallFunction* Text = Call(Graph, ToText, X + 220, 1900);
            UK2Node_CallFunction* Set = Call(Graph, SetText, X + 320, 1580);
            if (!Connect(Graph, Widget, Label->FindPin(UEdGraphSchema_K2::PN_Self))
                || !Connect(Graph, bScan ? Scan->FindPin(TEXT("Candidates")) : Hostiles->GetValuePin(), Length->FindPin(TEXT("TargetArray")))
                || !Connect(Graph, Length->GetReturnValuePin(), Text->FindPin(TEXT("Value")))
                || !Connect(Graph, Text->GetReturnValuePin(), Set->FindPin(TEXT("InText")))
                || !Connect(Graph, Label->GetValuePin(), Set->FindPin(UEdGraphSchema_K2::PN_Self))
                || !Connect(Graph, Exec, Set->FindPin(UEdGraphSchema_K2::PN_Execute))) { return 1; }
            Exec = Set->FindPinChecked(UEdGraphSchema_K2::PN_Then);
        }
        FKismetEditorUtilities::CompileBlueprint(Init);
        if (Init->Status == BS_Error) { return 1; }
        for (UBlueprint* Blueprint : {static_cast<UBlueprint*>(Hud), Init})
        {
            UPackage* Package = Blueprint->GetOutermost();
            const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
            if (!UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Filename)) { return 1; }
        }
        return 0;
    }

    if (Params.Contains(TEXT("-UsePathfinderEnemyScan")))
    {
        UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, TEXT("/Game/EnemyRadar/BP_RadarScanner.BP_RadarScanner"));
        UClass* Enemy = LoadObject<UClass>(nullptr, TEXT("/Script/FSD.EnemyDeepPathfinderCharacter"));
        if (!Blueprint || !Enemy || Blueprint->FunctionGraphs.Num() != 1) { return 1; }
        TArray<UK2Node_CallFunction*> Calls;
        Blueprint->FunctionGraphs[0]->GetNodesOfClass(Calls);
        UK2Node_CallFunction** Scan = Calls.FindByPredicate([](const UK2Node_CallFunction* Node)
        {
            return Node->FunctionReference.GetMemberName() == TEXT("GetAllActorsOfClass");
        });
        if (!Scan) { return 1; }
        (*Scan)->FindPinChecked(TEXT("ActorClass"))->DefaultObject = Enemy;
        FKismetEditorUtilities::CompileBlueprint(Blueprint);
        if (Blueprint->Status == BS_Error) { return 1; }
        UPackage* Package = Blueprint->GetOutermost();
        const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        return UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-UseEnemyClassScan")))
    {
        UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, TEXT("/Game/EnemyRadar/BP_RadarScanner.BP_RadarScanner"));
        UClass* Enemy = LoadObject<UClass>(nullptr, TEXT("/Script/FSD.EnemyPawn"));
        UFunction* Enumerate = UGameplayStatics::StaticClass()->FindFunctionByName(TEXT("GetAllActorsOfClass"));
        if (!Blueprint || Blueprint->FunctionGraphs.Num() != 1 || !Enemy || !Enumerate) { return 1; }
        UEdGraph* Graph = Blueprint->FunctionGraphs[0];
        TArray<UK2Node_CallFunction*> Calls;
        Graph->GetNodesOfClass(Calls);
        UK2Node_CallFunction* Old = nullptr;
        for (UK2Node_CallFunction* Node : Calls)
        {
            if (Node->FunctionReference.GetMemberName() == TEXT("SphereOverlapActors")) { Old = Node; break; }
        }
        if (!Old) { return 1; }
        const FName Then = UEdGraphSchema_K2::PN_Then;
        const FName Exec = UEdGraphSchema_K2::PN_Execute;
        auto SingleLink = [](UEdGraphPin* Pin) -> UEdGraphPin*
        {
            return Pin && Pin->LinkedTo.Num() == 1 ? Pin->LinkedTo[0] : nullptr;
        };
        UEdGraphPin* Before = SingleLink(Old->FindPin(Exec));
        UEdGraphPin* After = SingleLink(Old->FindPin(Then));
        UEdGraphPin* Context = SingleLink(Old->FindPin(TEXT("WorldContextObject")));
        UEdGraphPin* Candidates = SingleLink(Old->FindPin(TEXT("OutActors")));
        if (!Before || !After || !Context || !Candidates) { return 1; }

        TArray<UEdGraphNode*> Obsolete = {Old};
        for (const FName Pin : {FName(TEXT("SpherePos")), FName(TEXT("ObjectTypes"))})
        {
            UEdGraphPin* Link = SingleLink(Old->FindPin(Pin));
            if (Link) { Obsolete.AddUnique(Link->GetOwningNode()); }
        }
        UK2Node_CallFunction* All = Call(Graph, Enumerate, Old->NodePosX, Old->NodePosY);
        All->FindPinChecked(TEXT("ActorClass"))->DefaultObject = Enemy;
        for (UEdGraphNode* Node : Obsolete)
        {
            Node->BreakAllNodeLinks();
            Graph->RemoveNode(Node);
        }
        if (!Connect(Graph, Before, All->FindPin(Exec))
            || !Connect(Graph, All->FindPin(Then), After)
            || !Connect(Graph, Context, All->FindPin(TEXT("WorldContextObject")))
            || !Connect(Graph, All->FindPin(TEXT("OutActors")), Candidates))
        {
            return 1;
        }
        Blueprint->Status = BS_Dirty;
        FKismetEditorUtilities::CompileBlueprint(Blueprint);
        if (Blueprint->Status == BS_Error) { return 1; }
        UPackage* Package = Blueprint->GetOutermost();
        const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        Package->MarkPackageDirty();
        return UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-ShowRadarOnLanding")))
    {
        UBlueprint* Init = LoadObject<UBlueprint>(nullptr, TEXT("/Game/EnemyRadar/InitCave.InitCave"));
        UClass* DropPod = LoadObject<UClass>(nullptr, TEXT("/Script/FSD.DropPod"));
        if (!Init || Init->UbergraphPages.Num() != 1 || !DropPod
            || !FindFProperty<FProperty>(DropPod, TEXT("TransportState"))) { return 1; }
        UEdGraph* Graph = Init->UbergraphPages[0];
        TArray<UK2Node_VariableGet*> Gets;
        Graph->GetNodesOfClass(Gets);
        UK2Node_VariableGet** PodFlag = Gets.FindByPredicate([](const UK2Node_VariableGet* Node)
        {
            return Node->VariableReference.GetMemberName() == TEXT("IsInDropPod");
        });
        if (!PodFlag || (*PodFlag)->GetValuePin()->LinkedTo.Num() != 1) { return 1; }
        auto* InPod = Cast<UK2Node_IfThenElse>((*PodFlag)->GetValuePin()->LinkedTo[0]->GetOwningNode());
        if (!InPod || InPod->GetThenPin()->LinkedTo.Num() != 1 || InPod->GetElsePin()->LinkedTo.Num() != 1) { return 1; }
        UEdGraphPin* Hide = InPod->GetThenPin()->LinkedTo[0];
        UEdGraphPin* Show = InPod->GetElsePin()->LinkedTo[0];
        const FName Exec = UEdGraphSchema_K2::PN_Execute;
        const FName Then = UEdGraphSchema_K2::PN_Then;
        const FName Self = UEdGraphSchema_K2::PN_Self;
        auto* Find = Call(Graph, UGameplayStatics::StaticClass()->FindFunctionByName(TEXT("GetActorOfClass")), 1900, 2380);
        Find->FindPinChecked(TEXT("ActorClass"))->DefaultObject = DropPod;
        auto* Pod = AddNode<UK2Node_DynamicCast>(Graph, 2160, 2380);
        Pod->TargetType = DropPod;
        Pod->AllocateDefaultPins();
        auto* State = AddNode<UK2Node_VariableGet>(Graph, 2370, 2520);
        State->VariableReference.SetExternalMember(TEXT("TransportState"), DropPod);
        State->AllocateDefaultPins();
        auto* IsLanded = AddNode<UK2Node_EnumEquality>(Graph, 2600, 2520);
        IsLanded->AllocateDefaultPins();
        auto* Branch = AddNode<UK2Node_IfThenElse>(Graph, 2820, 2380);
        Branch->AllocateDefaultPins();
        InPod->GetThenPin()->BreakAllPinLinks();
        if (!Connect(Graph, Find->GetReturnValuePin(), Pod->GetCastSourcePin())
            || !Connect(Graph, InPod->GetThenPin(), Find->FindPin(Exec))
            || !Connect(Graph, Find->FindPin(Then), Pod->GetExecPin())
            || !Connect(Graph, Pod->GetInvalidCastPin(), Hide)
            || !Connect(Graph, Pod->GetCastResultPin(), State->FindPin(Self))
            || !Connect(Graph, State->GetValuePin(), IsLanded->FindPin(TEXT("A")))
            || !Connect(Graph, IsLanded->GetReturnValuePin(), Branch->GetConditionPin())
            || !Connect(Graph, Pod->GetValidCastPin(), Branch->FindPin(Exec))
            || !Connect(Graph, Branch->GetThenPin(), Show)
            || !Connect(Graph, Branch->GetElsePin(), Hide)) { return 1; }
        IsLanded->FindPinChecked(TEXT("B"))->DefaultValue = TEXT("Landed");
        FKismetEditorUtilities::CompileBlueprint(Init);
        if (Init->Status == BS_Error) { return 1; }
        UPackage* Package = Init->GetOutermost();
        const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        return UPackage::SavePackage(Package, Init, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-HideRadarDuringInsertion")))
    {
        UBlueprint* Init = LoadObject<UBlueprint>(nullptr, TEXT("/Game/EnemyRadar/InitCave.InitCave"));
        UWidgetBlueprint* Hud = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/EnemyRadar/WBP_EnemyRadar.WBP_EnemyRadar"));
        UClass* Character = LoadObject<UClass>(nullptr, TEXT("/Script/FSD.PlayerCharacter"));
        if (!Init || Init->UbergraphPages.Num() != 1 || !Hud || !Hud->WidgetTree || !Character
            || !FindFProperty<FBoolProperty>(Character, TEXT("IsInDropPod"))) { return 1; }
        UWidget* Root = Hud->WidgetTree->RootWidget;
        if (!Root) { return 1; }
        Root->SetVisibility(ESlateVisibility::Hidden);
        UEdGraph* Graph = Init->UbergraphPages[0];
        const FName Then = UEdGraphSchema_K2::PN_Then;
        const FName Execute = UEdGraphSchema_K2::PN_Execute;
        const FName Self = UEdGraphSchema_K2::PN_Self;
        TArray<UK2Node_CallFunction*> Calls;
        Graph->GetNodesOfClass(Calls);
        UK2Node_CallFunction* Draw = nullptr;
        for (UK2Node_CallFunction* Node : Calls)
        {
            if (Node->FunctionReference.GetMemberName() == TEXT("DrawRadarTeam")
                && Node->FindPinChecked(Then)->LinkedTo.Num() == 1
                && Cast<UK2Node_CallFunction>(Node->FindPinChecked(Then)->LinkedTo[0]->GetOwningNode())
                && CastChecked<UK2Node_CallFunction>(Node->FindPinChecked(Then)->LinkedTo[0]->GetOwningNode())->FunctionReference.GetMemberName() == TEXT("DrawRadarTeam"))
            {
                Draw = Node;
                break;
            }
        }
        if (!Draw) { return 1; }
        UEdGraphPin* DrawIn = Draw->FindPinChecked(Execute);
        UEdGraphPin* Target = Draw->FindPinChecked(Self);
        UEdGraphPin* Pawn = Draw->FindPinChecked(TEXT("Player"));
        if (DrawIn->LinkedTo.Num() != 1 || Target->LinkedTo.Num() != 1 || Pawn->LinkedTo.Num() != 1) { return 1; }
        UEdGraphPin* Before = DrawIn->LinkedTo[0];
        if (Cast<UK2Node_CallFunction>(Before->GetOwningNode())) { return 1; }
        UK2Node_DynamicCast* CastPlayer = AddNode<UK2Node_DynamicCast>(Graph, 1210, 2020);
        CastPlayer->TargetType = Character;
        CastPlayer->AllocateDefaultPins();
        UK2Node_VariableGet* Pod = AddNode<UK2Node_VariableGet>(Graph, 1460, 2020);
        Pod->VariableReference.SetExternalMember(TEXT("IsInDropPod"), Character);
        Pod->AllocateDefaultPins();
        UK2Node_IfThenElse* InPod = AddNode<UK2Node_IfThenElse>(Graph, 1670, 2020);
        InPod->AllocateDefaultPins();
        UFunction* SetVisibility = UWidget::StaticClass()->FindFunctionByName(TEXT("SetVisibility"));
        UK2Node_CallFunction* Show = Call(Graph, SetVisibility, 1910, 2020);
        UK2Node_CallFunction* Hide = Call(Graph, SetVisibility, 1910, 2200);
        Show->FindPinChecked(TEXT("InVisibility"))->DefaultValue = TEXT("HitTestInvisible");
        Hide->FindPinChecked(TEXT("InVisibility"))->DefaultValue = TEXT("Hidden");
        DrawIn->BreakAllPinLinks();
        if (!Connect(Graph, Pawn->LinkedTo[0], CastPlayer->GetCastSourcePin())
            || !Connect(Graph, Before, CastPlayer->GetExecPin())
            || !Connect(Graph, CastPlayer->GetValidCastPin(), InPod->FindPin(Execute))
            || !Connect(Graph, CastPlayer->GetInvalidCastPin(), Hide->FindPin(Execute))
            || !Connect(Graph, CastPlayer->GetCastResultPin(), Pod->FindPin(Self))
            || !Connect(Graph, Pod->GetValuePin(), InPod->GetConditionPin())
            || !Connect(Graph, InPod->GetThenPin(), Hide->FindPin(Execute))
            || !Connect(Graph, InPod->GetElsePin(), Show->FindPin(Execute))
            || !Connect(Graph, Target->LinkedTo[0], Show->FindPin(Self))
            || !Connect(Graph, Target->LinkedTo[0], Hide->FindPin(Self))
            || !Connect(Graph, Show->FindPin(Then), DrawIn)) { return 1; }
        // The viewport widget is hidden before the first refresh as well.
        Root->SetVisibility(ESlateVisibility::HitTestInvisible);
        for (UBlueprint* Blueprint : {static_cast<UBlueprint*>(Hud), Init})
        {
            FKismetEditorUtilities::CompileBlueprint(Blueprint);
            if (Blueprint->Status == BS_Error) { return 1; }
            if (Blueprint == Hud)
            {
                UUserWidget* Defaults = Cast<UUserWidget>(Hud->GeneratedClass->GetDefaultObject());
                if (!Defaults) { return 1; }
                Defaults->SetVisibility(ESlateVisibility::Hidden);
            }
            UPackage* Package = Blueprint->GetOutermost();
            const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
            if (!UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Filename)) { return 1; }
        }
        return 0;
    }

    if (Params.Contains(TEXT("-UseRoundRadarDots")))
    {
        UWidgetBlueprint* Hud = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/EnemyRadar/WBP_EnemyRadar.WBP_EnemyRadar"));
        UTexture2D* Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Game/EnemyRadar/T_RadarDot.T_RadarDot"));
        if (!Hud || !Hud->WidgetTree || !Texture) { return 1; }
        UBorder* Player = Cast<UBorder>(Hud->WidgetTree->FindWidget(TEXT("PlayerDot")));
        if (!Player) { return 1; }
        Player->SetBrushFromTexture(Texture);
        for (const TCHAR* Name : {TEXT("HostileDots"), TEXT("FriendlyDots")})
        {
            UCanvasPanel* Layer = Cast<UCanvasPanel>(Hud->WidgetTree->FindWidget(FName(Name)));
            if (!Layer || Layer->GetChildrenCount() != 48) { return 1; }
            for (UWidget* Child : Layer->GetAllChildren())
            {
                UBorder* Dot = Cast<UBorder>(Child);
                if (!Dot) { return 1; }
                Dot->SetBrushFromTexture(Texture);
            }
        }
        FKismetEditorUtilities::CompileBlueprint(Hud);
        if (Hud->Status == BS_Error) { return 1; }
        UPackage* Package = Hud->GetOutermost();
        const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        return UPackage::SavePackage(Package, Hud, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-UseCenteredRadar")))
    {
        UWidgetBlueprint* Hud = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/EnemyRadar/WBP_EnemyRadar.WBP_EnemyRadar"));
        UBlueprint* Init = LoadObject<UBlueprint>(nullptr, TEXT("/Game/EnemyRadar/InitCave.InitCave"));
        if (!Hud || !Hud->WidgetTree || !Init || Init->UbergraphPages.Num() != 1) { return 1; }
        UWidget* Panel = Hud->WidgetTree->FindWidget(TEXT("RadarPanel"));
        UCanvasPanelSlot* Slot = Panel ? Cast<UCanvasPanelSlot>(Panel->Slot) : nullptr;
        if (!Slot) { return 1; }
        Slot->SetAnchors(FAnchors(0.485f, 0.625f));
        Slot->SetPosition(FVector2D(-84, -100));
        for (const TCHAR* Name : {TEXT("EastWest"), TEXT("NorthSouth"), TEXT("ScanCaption"),
              TEXT("DiagnosticScan"), TEXT("HostileCaption"), TEXT("DiagnosticHostile"), TEXT("RangeLabel")})
        {
            UWidget* Widget = Hud->WidgetTree->FindWidget(FName(Name));
            if (!Widget) { return 1; }
            Widget->SetVisibility(ESlateVisibility::Collapsed);
        }
        TArray<UK2Node_CallFunction*> Calls;
        Init->UbergraphPages[0]->GetNodesOfClass(Calls);
        UK2Node_CallFunction** Timer = Calls.FindByPredicate([](const UK2Node_CallFunction* Node)
        {
            return Node->FunctionReference.GetMemberName() == TEXT("K2_SetTimer")
                && Node->FindPinChecked(TEXT("FunctionName"))->DefaultValue == TEXT("RefreshRadarTargets");
        });
        if (!Timer) { return 1; }
        (*Timer)->FindPinChecked(TEXT("Time"))->DefaultValue = TEXT("0.016666667");
        for (UBlueprint* Blueprint : {static_cast<UBlueprint*>(Hud), Init})
        {
            FKismetEditorUtilities::CompileBlueprint(Blueprint);
            if (Blueprint->Status == BS_Error) { return 1; }
            UPackage* Package = Blueprint->GetOutermost();
            const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
            if (!UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Filename)) { return 1; }
        }
        return 0;
    }

    if (Params.Contains(TEXT("-UseCircularRadar")))
    {
        UWidgetBlueprint* Blueprint = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/EnemyRadar/WBP_EnemyRadar.WBP_EnemyRadar"));
        UTexture2D* Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Game/EnemyRadar/T_RadarCircle.T_RadarCircle"));
        if (!Blueprint || !Texture) { return 1; }
        UBorder* Backdrop = Cast<UBorder>(Blueprint->WidgetTree->FindWidget(TEXT("Backdrop")));
        UCanvasPanelSlot* Slot = Backdrop ? Cast<UCanvasPanelSlot>(Backdrop->Slot) : nullptr;
        if (!Slot) { return 1; }
        Backdrop->SetBrushFromTexture(Texture);
        Backdrop->SetBrushColor(FLinearColor::White);
        Slot->SetPosition(FVector2D(8, 24));
        Slot->SetSize(FVector2D(152, 152));
        Blueprint->Status = BS_Dirty;
        FKismetEditorUtilities::CompileBlueprint(Blueprint);
        if (Blueprint->Status == BS_Error) { return 1; }
        UPackage* Package = Blueprint->GetOutermost();
        const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        Package->MarkPackageDirty();
        return UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-RemoveAudioProbe")))
    {
        UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, TEXT("/Game/EnemyRadar/InitCave.InitCave"));
        if (!Blueprint || Blueprint->UbergraphPages.Num() != 1) { return 1; }
        UEdGraph* Graph = Blueprint->UbergraphPages[0];
        TArray<UK2Node_CallFunction*> Calls;
        Graph->GetNodesOfClass(Calls);
        UK2Node_CallFunction* Sound = nullptr;
        UK2Node_CallFunction* Print = nullptr;
        for (UK2Node_CallFunction* Call : Calls)
        {
            const FName Name = Call->FunctionReference.GetMemberName();
            if (Name == TEXT("PlaySound2D")
                && Call->FindPinChecked(TEXT("Sound"))->DefaultObject
                && Call->FindPinChecked(TEXT("Sound"))->DefaultObject->GetFName() == TEXT("RadarProbeTone"))
            {
                Sound = Call;
            }
            if (Name == TEXT("PrintString")
                && Call->FindPinChecked(TEXT("InString"))->DefaultValue == TEXT("Enemy Radar: InitCave loaded"))
            {
                Print = Call;
            }
        }
        const FName Then = UEdGraphSchema_K2::PN_Then;
        const FName Exec = UEdGraphSchema_K2::PN_Execute;
        if (!Sound || !Print
            || Print->FindPinChecked(Exec)->LinkedTo.Num() != 1
            || Print->FindPinChecked(Then)->LinkedTo.Num() != 1
            || Print->FindPinChecked(Then)->LinkedTo[0] != Sound->FindPinChecked(Exec)
            || Sound->FindPinChecked(Then)->LinkedTo.Num() != 1)
        {
            UE_LOG(LogTemp, Error, TEXT("Unexpected probe graph; preserving it"));
            return 1;
        }
        UEdGraphPin* Begin = Print->FindPinChecked(Exec)->LinkedTo[0];
        UEdGraphPin* Timer = Sound->FindPinChecked(Then)->LinkedTo[0];
        Print->BreakAllNodeLinks();
        Sound->BreakAllNodeLinks();
        Graph->RemoveNode(Print);
        Graph->RemoveNode(Sound);
        if (!Connect(Graph, Begin, Timer)) { return 1; }
        Blueprint->Status = BS_Dirty;
        FKismetEditorUtilities::CompileBlueprint(Blueprint);
        if (Blueprint->Status == BS_Error) { return 1; }
        UPackage* Package = Blueprint->GetOutermost();
        const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        Package->MarkPackageDirty();
        return UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-ValidateRadarDots")))
    {
        UClass* Class = LoadObject<UClass>(nullptr, TEXT("/Game/EnemyRadarExtended/WBP_EnemyRadar.WBP_EnemyRadar_C"));
        UFunction* Draw = Class ? Class->FindFunctionByName(TEXT("DrawRadarTeam")) : nullptr;
        FObjectProperty* PlayerArg = Draw ? FindFProperty<FObjectProperty>(Draw, TEXT("Player")) : nullptr;
        FObjectProperty* PanelArg = Draw ? FindFProperty<FObjectProperty>(Draw, TEXT("Panel")) : nullptr;
        FArrayProperty* ContactsArg = Draw ? FindFProperty<FArrayProperty>(Draw, TEXT("Contacts")) : nullptr;
        FObjectProperty* Element = ContactsArg ? CastField<FObjectProperty>(ContactsArg->Inner) : nullptr;
        if (!PlayerArg || !PanelArg || !ContactsArg || !Element)
        {
            UE_LOG(LogTemp, Error, TEXT("Radar draw function does not have its expected arguments"));
            return 1;
        }

        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        UUserWidget* Widget = NewObject<UUserWidget>(World, Class);
        Widget->Initialize();
        UCanvasPanel* Hostile = Cast<UCanvasPanel>(Widget->GetWidgetFromName(TEXT("HostileDots")));
        UCanvasPanel* Friendly = Cast<UCanvasPanel>(Widget->GetWidgetFromName(TEXT("FriendlyDots")));
        ATargetPoint* Player = World->SpawnActor<ATargetPoint>(FVector::ZeroVector, FRotator(0, 90, 0));
        ATargetPoint* Target = World->SpawnActor<ATargetPoint>(FVector(250, 500, 0), FRotator::ZeroRotator);
        if (!Hostile || !Friendly || !Player || !Target
            || Hostile->GetChildrenCount() != 48 || Friendly->GetChildrenCount() != 48)
        {
            UE_LOG(LogTemp, Error, TEXT("Could not construct the radar HUD test scene"));
            return 1;
        }

        auto Paint = [&](UCanvasPanel* Panel, bool bHasTarget)
        {
            FStructOnScope Storage(Draw);
            uint8* Params = Storage.GetStructMemory();
            PlayerArg->SetObjectPropertyValue_InContainer(Params, Player);
            PanelArg->SetObjectPropertyValue_InContainer(Params, Panel);
            FScriptArrayHelper Contacts(ContactsArg, ContactsArg->ContainerPtrToValuePtr<void>(Params));
            if (bHasTarget)
            {
                const int32 Index = Contacts.AddValue();
                Element->SetObjectPropertyValue(Contacts.GetRawPtr(Index), Target);
            }
            Widget->ProcessEvent(Draw, Params);
        };
        UWidget* RedDot = Hostile->GetChildAt(0);
        UWidget* GreenDot = Friendly->GetChildAt(0);
        Paint(Hostile, true);
        const UCanvasPanelSlot* RedSlot = CastChecked<UCanvasPanelSlot>(RedDot->Slot);
        const bool bProjection = RedDot->GetVisibility() == ESlateVisibility::HitTestInvisible
            && RedSlot->GetPosition().Equals(FVector2D(66, 64), 0.01f)
            && Hostile->GetChildAt(1)->GetVisibility() == ESlateVisibility::Hidden;
        Paint(Hostile, false);
        const bool bClears = RedDot->GetVisibility() == ESlateVisibility::Hidden;
        Paint(Friendly, true);
        const bool bFriendly = GreenDot->GetVisibility() == ESlateVisibility::HitTestInvisible
            && RedDot->GetVisibility() == ESlateVisibility::Hidden
            && CastChecked<UCanvasPanelSlot>(GreenDot->Slot)->GetPosition().Equals(FVector2D(66, 64), 0.01f);
        World->DestroyWorld(false);
        if (!bProjection || !bClears || !bFriendly)
        {
            UE_LOG(LogTemp, Error, TEXT("Radar HUD execution failed: projection=%d clear=%d friendly=%d"), bProjection, bClears, bFriendly);
            return 1;
        }
        UE_LOG(LogTemp, Display, TEXT("Radar HUD execution passed: yaw projection, stale point removal and friendly point"));
        return 0;
    }

    if (Params.Contains(TEXT("-CreateRadarDots")))
    {
        UWidgetBlueprint* Blueprint = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/EnemyRadar/WBP_EnemyRadar.WBP_EnemyRadar"));
        UBlueprint* Standard = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
        if (!Blueprint || !Standard)
        {
            return 1;
        }
        UWidgetTree* Tree = Blueprint->WidgetTree;
        UCanvasPanel* Radar = Cast<UCanvasPanel>(Tree->FindWidget(TEXT("RadarPanel")));
        if (!Radar || Tree->FindWidget(TEXT("HostileDots")))
        {
            return 1;
        }
        constexpr int32 DotCountPerTeam = 48;
        for (const bool bFriendly : {false, true})
        {
            const FName PanelName = bFriendly ? TEXT("FriendlyDots") : TEXT("HostileDots");
            UCanvasPanel* Layer = Tree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), PanelName);
            Layer->bIsVariable = true;
            UCanvasPanelSlot* LayerSlot = Radar->AddChildToCanvas(Layer);
            LayerSlot->SetOffsets(FMargin(0, 0, 168, 188));
            const FLinearColor Color = bFriendly
                ? FLinearColor(0.15f, 0.92f, 0.38f, 1.0f)
                : FLinearColor(0.98f, 0.18f, 0.20f, 1.0f);
            for (int32 Index = 0; Index < DotCountPerTeam; ++Index)
            {
                const FName DotName(*FString::Printf(TEXT("%s_%02d"), *PanelName.ToString(), Index));
                UBorder* Dot = Tree->ConstructWidget<UBorder>(UBorder::StaticClass(), DotName);
                Dot->SetBrushColor(Color);
                Dot->SetVisibility(ESlateVisibility::Hidden);
                UCanvasPanelSlot* Slot = Layer->AddChildToCanvas(Dot);
                Slot->SetSize(FVector2D(5, 5));
                Slot->SetAlignment(FVector2D(0.5f, 0.5f));
            }
        }

        UEdGraph* LoopGraph = nullptr;
        for (UEdGraph* Macro : Standard->MacroGraphs)
        {
            if (Macro && Macro->GetFName() == TEXT("ForEachLoop")) { LoopGraph = Macro; break; }
        }
        if (!LoopGraph) { return 1; }
        UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("DrawRadarTeam"),
            UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
        FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Graph, true, nullptr);
        TArray<UK2Node_FunctionEntry*> Entries;
        Graph->GetNodesOfClass(Entries);
        if (Entries.Num() != 1) { return 1; }
        UK2Node_FunctionEntry* Entry = Entries[0];
        FEdGraphPinType ObjectType;
        ObjectType.PinCategory = UEdGraphSchema_K2::PC_Object;
        ObjectType.PinSubCategoryObject = AActor::StaticClass();
        UEdGraphPin* Player = Entry->CreateUserDefinedPin(TEXT("Player"), ObjectType, EGPD_Output);
        ObjectType.ContainerType = EPinContainerType::Array;
        UEdGraphPin* Contacts = Entry->CreateUserDefinedPin(TEXT("Contacts"), ObjectType, EGPD_Output);
        ObjectType.ContainerType = EPinContainerType::None;
        ObjectType.PinSubCategoryObject = UCanvasPanel::StaticClass();
        UEdGraphPin* Panel = Entry->CreateUserDefinedPin(TEXT("Panel"), ObjectType, EGPD_Output);
        const FName Then = UEdGraphSchema_K2::PN_Then;
        const FName Exec = UEdGraphSchema_K2::PN_Execute;
        const FName Self = UEdGraphSchema_K2::PN_Self;

        auto Fn = [&](UClass* Owner, const FName Name, int32 X, int32 Y)
        {
            UFunction* Found = Owner->FindFunctionByName(Name);
            check(Found);
            return Call(Graph, Found, X, Y);
        };
        auto Math = [&](const FName Name, int32 X, int32 Y)
        {
            return Fn(UKismetMathLibrary::StaticClass(), Name, X, Y);
        };

        UK2Node_CallFunction* Children = Fn(UPanelWidget::StaticClass(), TEXT("GetAllChildren"), 310, 0);
        UK2Node_MacroInstance* Loop = AddNode<UK2Node_MacroInstance>(Graph, 550, 0);
        Loop->SetMacroGraph(LoopGraph);
        Loop->AllocateDefaultPins();
        UK2Node_CallArrayFunction* HasContact = AddNode<UK2Node_CallArrayFunction>(Graph, 550, 240);
        HasContact->SetFromFunction(UKismetArrayLibrary::StaticClass()->FindFunctionByName(TEXT("Array_IsValidIndex")));
        HasContact->AllocateDefaultPins();
        UK2Node_IfThenElse* Branch = AddNode<UK2Node_IfThenElse>(Graph, 830, 0);
        Branch->AllocateDefaultPins();
        UK2Node_CallFunction* Show = Fn(UWidget::StaticClass(), TEXT("SetVisibility"), 1900, 0);
        UK2Node_CallFunction* Hide = Fn(UWidget::StaticClass(), TEXT("SetVisibility"), 1060, -170);
        Show->FindPinChecked(TEXT("InVisibility"))->DefaultValue = TEXT("HitTestInvisible");
        Hide->FindPinChecked(TEXT("InVisibility"))->DefaultValue = TEXT("Hidden");
        UK2Node_GetArrayItem* Contact = AddNode<UK2Node_GetArrayItem>(Graph, 820, 250);
        Contact->AllocateDefaultPins();

        UK2Node_CallFunction* PlayerPos = Fn(AActor::StaticClass(), TEXT("K2_GetActorLocation"), 785, 560);
        UK2Node_CallFunction* TargetPos = Fn(AActor::StaticClass(), TEXT("K2_GetActorLocation"), 1040, 250);
        UK2Node_CallFunction* Delta = Math(TEXT("Subtract_VectorVector"), 1300, 250);
        UK2Node_CallFunction* Rotation = Fn(AActor::StaticClass(), TEXT("K2_GetActorRotation"), 785, 760);
        UK2Node_CallFunction* Angles = Math(TEXT("BreakRotator"), 1040, 760);
        UK2Node_CallFunction* OnlyYaw = Math(TEXT("MakeRotator"), 1300, 760);
        UK2Node_CallFunction* Local = Math(TEXT("LessLess_VectorRotator"), 1500, 250);
        UK2Node_CallFunction* Components = Math(TEXT("BreakVector"), 1710, 250);
        UK2Node_CallFunction* XScale = Math(TEXT("Multiply_FloatFloat"), 1930, 250);
        UK2Node_CallFunction* YScale = Math(TEXT("Multiply_FloatFloat"), 1930, 460);
        XScale->FindPinChecked(TEXT("B"))->DefaultValue = TEXT("0.072");
        YScale->FindPinChecked(TEXT("B"))->DefaultValue = TEXT("-0.072");
        UK2Node_CallFunction* XCenter = Math(TEXT("Add_FloatFloat"), 2130, 250);
        UK2Node_CallFunction* YCenter = Math(TEXT("Add_FloatFloat"), 2130, 460);
        XCenter->FindPinChecked(TEXT("B"))->DefaultValue = TEXT("84.0");
        YCenter->FindPinChecked(TEXT("B"))->DefaultValue = TEXT("100.0");
        UK2Node_CallFunction* ScreenPosition = Math(TEXT("MakeVector2D"), 2360, 250);
        UK2Node_CallFunction* Slot = Fn(UWidgetLayoutLibrary::StaticClass(), TEXT("SlotAsCanvasSlot"), 1100, 480);
        UK2Node_CallFunction* Position = Fn(UCanvasPanelSlot::StaticClass(), TEXT("SetPosition"), 2630, 0);

        UEdGraphPin* Dot = Loop->FindPin(TEXT("Array Element"));
        UEdGraphPin* Index = Loop->FindPin(TEXT("Array Index"));
        if (!Connect(Graph, Entry->FindPin(Then), Loop->FindPin(TEXT("Exec")))
            || !Connect(Graph, Panel, Children->FindPin(Self))
            || !Connect(Graph, Children->GetReturnValuePin(), Loop->FindPin(TEXT("Array")))
            || !Connect(Graph, Loop->FindPin(TEXT("LoopBody")), Branch->FindPin(Exec))
            || !Connect(Graph, Contacts, HasContact->FindPin(TEXT("TargetArray")))
            || !Connect(Graph, Index, HasContact->FindPin(TEXT("IndexToTest")))
            || !Connect(Graph, HasContact->GetReturnValuePin(), Branch->GetConditionPin())
            || !Connect(Graph, Branch->GetElsePin(), Hide->FindPin(Exec))
            || !Connect(Graph, Dot, Hide->FindPin(Self))
            || !Connect(Graph, Branch->GetThenPin(), Show->FindPin(Exec))
            || !Connect(Graph, Dot, Show->FindPin(Self))
            || !Connect(Graph, Contacts, Contact->GetTargetArrayPin())
            || !Connect(Graph, Index, Contact->GetIndexPin())
            || !Connect(Graph, Contact->GetResultPin(), TargetPos->FindPin(Self))
            || !Connect(Graph, Player, PlayerPos->FindPin(Self))
            || !Connect(Graph, Player, Rotation->FindPin(Self))
            || !Connect(Graph, TargetPos->GetReturnValuePin(), Delta->FindPin(TEXT("A")))
            || !Connect(Graph, PlayerPos->GetReturnValuePin(), Delta->FindPin(TEXT("B")))
            || !Connect(Graph, Rotation->GetReturnValuePin(), Angles->FindPin(TEXT("InRot")))
            || !Connect(Graph, Angles->FindPin(TEXT("Yaw")), OnlyYaw->FindPin(TEXT("Yaw")))
            || !Connect(Graph, Delta->GetReturnValuePin(), Local->FindPin(TEXT("A")))
            || !Connect(Graph, OnlyYaw->GetReturnValuePin(), Local->FindPin(TEXT("B")))
            || !Connect(Graph, Local->GetReturnValuePin(), Components->FindPin(TEXT("InVec")))
            || !Connect(Graph, Components->FindPin(TEXT("Y")), XScale->FindPin(TEXT("A")))
            || !Connect(Graph, Components->FindPin(TEXT("X")), YScale->FindPin(TEXT("A")))
            || !Connect(Graph, XScale->GetReturnValuePin(), XCenter->FindPin(TEXT("A")))
            || !Connect(Graph, YScale->GetReturnValuePin(), YCenter->FindPin(TEXT("A")))
            || !Connect(Graph, XCenter->GetReturnValuePin(), ScreenPosition->FindPin(TEXT("X")))
            || !Connect(Graph, YCenter->GetReturnValuePin(), ScreenPosition->FindPin(TEXT("Y")))
            || !Connect(Graph, Dot, Slot->FindPin(TEXT("Widget")))
            || !Connect(Graph, Show->FindPin(Then), Position->FindPin(Exec))
            || !Connect(Graph, Slot->GetReturnValuePin(), Position->FindPin(Self))
            || !Connect(Graph, ScreenPosition->GetReturnValuePin(), Position->FindPin(TEXT("InPosition"))))
        {
            return 1;
        }
        Blueprint->Status = BS_Dirty;
        FKismetEditorUtilities::CompileBlueprint(Blueprint);
        if (Blueprint->Status == BS_Error) { return 1; }
        UPackage* Package = Blueprint->GetOutermost();
        const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        Package->MarkPackageDirty();
        return UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-WireRadarDots")))
    {
        UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, TEXT("/Game/EnemyRadar/InitCave.InitCave"));
        UClass* Hud = LoadObject<UClass>(nullptr, TEXT("/Game/EnemyRadarExtended/WBP_EnemyRadar.WBP_EnemyRadar_C"));
        UFunction* Draw = Hud ? Hud->FindFunctionByName(TEXT("DrawRadarTeam")) : nullptr;
        if (!Blueprint || Blueprint->UbergraphPages.Num() != 1 || !Draw)
        {
            return 1;
        }
        UEdGraph* Graph = Blueprint->UbergraphPages[0];
        const FName WidgetName(TEXT("RadarHudWidget"));
        FEdGraphPinType WidgetType;
        WidgetType.PinCategory = UEdGraphSchema_K2::PC_Object;
        WidgetType.PinSubCategoryObject = Hud;
        if (!FBlueprintEditorUtils::AddMemberVariable(Blueprint, WidgetName, WidgetType))
        {
            return 1;
        }

        TArray<UK2Node_CallFunction*> Calls;
        Graph->GetNodesOfClass(Calls);
        UK2Node_CallFunction* Viewport = nullptr;
        UK2Node_CallFunction* Create = nullptr;
        UK2Node_CallFunction* Scan = nullptr;
        for (UK2Node_CallFunction* Node : Calls)
        {
            const FName Name = Node->FunctionReference.GetMemberName();
            if (Name == TEXT("AddToViewport")) { Viewport = Node; }
            if (Name == TEXT("Create")) { Create = Node; }
            if (Name == TEXT("ScanNearbyEnemies")) { Scan = Node; }
        }
        TArray<UK2Node_MacroInstance*> Loops;
        Graph->GetNodesOfClass(Loops);
        if (!Viewport || !Create || !Scan || Loops.Num() != 1)
        {
            return 1;
        }
        const FName Then = UEdGraphSchema_K2::PN_Then;
        const FName Exec = UEdGraphSchema_K2::PN_Execute;
        const FName Self = UEdGraphSchema_K2::PN_Self;
        UEdGraphPin* PlayerIn = Scan->FindPinChecked(TEXT("Player"));
        UEdGraphPin* Completed = Loops[0]->FindPinChecked(TEXT("Completed"));
        if (PlayerIn->LinkedTo.Num() != 1 || Completed->LinkedTo.Num() != 0)
        {
            return 1;
        }
        UEdGraphPin* Player = PlayerIn->LinkedTo[0];
        UK2Node_DynamicCast* WidgetCast = AddNode<UK2Node_DynamicCast>(Graph, Viewport->NodePosX, Viewport->NodePosY + 240);
        WidgetCast->TargetType = Hud;
        WidgetCast->AllocateDefaultPins();
        WidgetCast->SetPurity(true);
        UK2Node_VariableSet* SaveWidget = AddNode<UK2Node_VariableSet>(Graph, Viewport->NodePosX + 370, Viewport->NodePosY);
        SaveWidget->VariableReference.SetSelfMember(WidgetName);
        SaveWidget->AllocateDefaultPins();
        auto Variable = [&](const FName Name, UClass* Owner, int32 X, int32 Y)
        {
            UK2Node_VariableGet* Node = AddNode<UK2Node_VariableGet>(Graph, X, Y);
            if (Owner) { Node->VariableReference.SetExternalMember(Name, Owner); }
            else { Node->VariableReference.SetSelfMember(Name); }
            Node->AllocateDefaultPins();
            return Node;
        };
        UEdGraphPin* Widget = Variable(WidgetName, nullptr, 860, 1800)->GetValuePin();
        UK2Node_CallFunction* Valid = Call(Graph,
            UKismetSystemLibrary::StaticClass()->FindFunctionByName(TEXT("IsValid")), 1090, 1800);
        UK2Node_IfThenElse* Guard = AddNode<UK2Node_IfThenElse>(Graph, 1150, 1580);
        Guard->AllocateDefaultPins();
        UK2Node_CallFunction* Red = Call(Graph, Draw, 1500, 1580);
        UK2Node_CallFunction* Green = Call(Graph, Draw, 1980, 1580);
        UK2Node_VariableGet* RedPanel = Variable(TEXT("HostileDots"), Hud, 1280, 1800);
        UK2Node_VariableGet* GreenPanel = Variable(TEXT("FriendlyDots"), Hud, 1760, 1800);
        UEdGraphPin* RedTargets = Variable(TEXT("HostileRadarTargets"), nullptr, 1280, 1890)->GetValuePin();
        UEdGraphPin* GreenTargets = Variable(TEXT("FriendlyRadarTargets"), nullptr, 1760, 1890)->GetValuePin();

        if (!Connect(Graph, Create->GetReturnValuePin(), WidgetCast->GetCastSourcePin())
            || !Connect(Graph, Viewport->FindPin(Then), SaveWidget->FindPin(Exec))
            || !Connect(Graph, WidgetCast->GetCastResultPin(), SaveWidget->FindPin(WidgetName))
            || !Connect(Graph, Completed, Guard->FindPin(Exec))
            || !Connect(Graph, Widget, Valid->FindPin(TEXT("Object")))
            || !Connect(Graph, Valid->GetReturnValuePin(), Guard->GetConditionPin())
            || !Connect(Graph, Guard->GetThenPin(), Red->FindPin(Exec))
            || !Connect(Graph, Red->FindPin(Then), Green->FindPin(Exec))
            || !Connect(Graph, Widget, RedPanel->FindPin(Self))
            || !Connect(Graph, Widget, GreenPanel->FindPin(Self))
            || !Connect(Graph, Widget, Red->FindPin(Self))
            || !Connect(Graph, Widget, Green->FindPin(Self))
            || !Connect(Graph, Player, Red->FindPin(TEXT("Player")))
            || !Connect(Graph, Player, Green->FindPin(TEXT("Player")))
            || !Connect(Graph, RedTargets, Red->FindPin(TEXT("Contacts")))
            || !Connect(Graph, GreenTargets, Green->FindPin(TEXT("Contacts")))
            || !Connect(Graph, RedPanel->GetValuePin(), Red->FindPin(TEXT("Panel")))
            || !Connect(Graph, GreenPanel->GetValuePin(), Green->FindPin(TEXT("Panel"))))
        {
            return 1;
        }
        Blueprint->Status = BS_Dirty;
        FKismetEditorUtilities::CompileBlueprint(Blueprint);
        if (Blueprint->Status == BS_Error) { return 1; }
        UPackage* Package = Blueprint->GetOutermost();
        const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        Package->MarkPackageDirty();
        return UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-CreateRadarHud")))
    {
        const FString Path = TEXT("/Game/EnemyRadar/WBP_EnemyRadar");
        const FString Filename = FPackageName::LongPackageNameToFilename(Path, FPackageName::GetAssetPackageExtension());
        if (FPaths::FileExists(Filename))
        {
            UE_LOG(LogTemp, Error, TEXT("Radar HUD already exists; preserving it"));
            return 1;
        }
        UPackage* Package = CreatePackage(*Path);
        UWidgetBlueprint* Blueprint = CastChecked<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(
            UUserWidget::StaticClass(), Package, TEXT("WBP_EnemyRadar"), BPTYPE_Normal,
            UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
        UWidgetTree* Tree = Blueprint->WidgetTree;
        UCanvasPanel* Root = Tree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Viewport"));
        Root->SetVisibility(ESlateVisibility::HitTestInvisible);
        Tree->RootWidget = Root;

        UCanvasPanel* Panel = Tree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RadarPanel"));
        UCanvasPanelSlot* PanelSlot = Root->AddChildToCanvas(Panel);
        PanelSlot->SetPosition(FVector2D(24, 100));
        PanelSlot->SetSize(FVector2D(168, 188));

        auto Place = [&](UWidget* Widget, FVector2D Position, FVector2D Size)
        {
            UCanvasPanelSlot* Slot = Panel->AddChildToCanvas(Widget);
            Slot->SetPosition(Position);
            Slot->SetSize(Size);
        };
        auto Bar = [&](const FName Name, FVector2D Position, FVector2D Size, FLinearColor Color)
        {
            UBorder* Widget = Tree->ConstructWidget<UBorder>(UBorder::StaticClass(), Name);
            Widget->SetBrushColor(Color);
            Place(Widget, Position, Size);
        };
        Bar(TEXT("Backdrop"), FVector2D::ZeroVector, FVector2D(168, 188), FLinearColor(0.012f, 0.022f, 0.03f, 0.8f));
        const FLinearColor Grid(0.21f, 0.42f, 0.43f, 0.6f);
        Bar(TEXT("EastWest"), FVector2D(12, 100), FVector2D(144, 1), Grid);
        Bar(TEXT("NorthSouth"), FVector2D(84, 28), FVector2D(1, 144), Grid);
        Bar(TEXT("PlayerDot"), FVector2D(81, 97), FVector2D(7, 7), FLinearColor(0.78f, 0.94f, 0.95f, 1.0f));

        UTextBlock* Label = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("RangeLabel"));
        Label->SetText(FText::FromString(TEXT("RADAR  10 m")));
        FSlateFontInfo Font = Label->Font;
        Font.Size = 13;
        Label->SetFont(Font);
        Label->SetColorAndOpacity(FSlateColor(FLinearColor(0.77f, 0.92f, 0.94f, 1.0f)));
        Place(Label, FVector2D(12, 6), FVector2D(145, 20));

        Blueprint->Status = BS_Dirty;
        FKismetEditorUtilities::CompileBlueprint(Blueprint);
        if (Blueprint->Status == BS_Error)
        {
            return 1;
        }
        FAssetRegistryModule::AssetCreated(Blueprint);
        Package->MarkPackageDirty();
        return UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-MountRadarHud")))
    {
        UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, TEXT("/Game/EnemyRadar/InitCave.InitCave"));
        UClass* RadarHud = LoadObject<UClass>(nullptr, TEXT("/Game/EnemyRadarExtended/WBP_EnemyRadar.WBP_EnemyRadar_C"));
        if (!Blueprint || Blueprint->UbergraphPages.Num() != 1 || !RadarHud)
        {
            return 1;
        }
        UEdGraph* Graph = Blueprint->UbergraphPages[0];
        TArray<UK2Node_CallFunction*> Calls;
        Graph->GetNodesOfClass(Calls);
        UK2Node_CallFunction* Timer = nullptr;
        for (UK2Node_CallFunction* Existing : Calls)
        {
            if (Existing->FunctionReference.GetMemberName() == TEXT("K2_SetTimer")
                && Existing->FindPinChecked(TEXT("FunctionName"))->DefaultValue == TEXT("RefreshRadarTargets"))
            {
                Timer = Existing;
                break;
            }
        }

        const FName Then = UEdGraphSchema_K2::PN_Then;
        const FName Execute = UEdGraphSchema_K2::PN_Execute;
        UEdGraphPin* AfterTimer = Timer ? Timer->FindPin(Then) : nullptr;
        if (!AfterTimer || AfterTimer->LinkedTo.Num() != 0)
        {
            return 1;
        }

        const int32 X = Timer->NodePosX + 450;
        const int32 Y = Timer->NodePosY;
        UK2Node_CallFunction* Controller = Call(Graph,
            UGameplayStatics::StaticClass()->FindFunctionByName(TEXT("GetPlayerController")), X, Y + 210);
        UK2Node_CallFunction* IsValid = Call(Graph,
            UKismetSystemLibrary::StaticClass()->FindFunctionByName(TEXT("IsValid")), X + 220, Y + 210);
        UK2Node_IfThenElse* Branch = AddNode<UK2Node_IfThenElse>(Graph, X + 240, Y);
        Branch->AllocateDefaultPins();
        UK2Node_CallFunction* Create = Call(Graph,
            UWidgetBlueprintLibrary::StaticClass()->FindFunctionByName(TEXT("Create")), X + 450, Y);
        Create->FindPinChecked(TEXT("WidgetType"))->DefaultObject = RadarHud;
        UK2Node_CallFunction* Add = Call(Graph,
            UUserWidget::StaticClass()->FindFunctionByName(TEXT("AddToViewport")), X + 770, Y);

        if (!Connect(Graph, AfterTimer, Branch->FindPin(Execute))
            || !Connect(Graph, Controller->GetReturnValuePin(), IsValid->FindPin(TEXT("Object")))
            || !Connect(Graph, IsValid->GetReturnValuePin(), Branch->GetConditionPin())
            || !Connect(Graph, Branch->GetThenPin(), Create->FindPin(Execute))
            || !Connect(Graph, Controller->GetReturnValuePin(), Create->FindPin(TEXT("OwningPlayer")))
            || !Connect(Graph, Create->FindPin(Then), Add->FindPin(Execute))
            || !Connect(Graph, Create->GetReturnValuePin(), Add->FindPin(UEdGraphSchema_K2::PN_Self)))
        {
            return 1;
        }

        Blueprint->Status = BS_Dirty;
        FKismetEditorUtilities::CompileBlueprint(Blueprint);
        if (Blueprint->Status == BS_Error)
        {
            return 1;
        }
        UPackage* Package = Blueprint->GetOutermost();
        const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        Package->MarkPackageDirty();
        return UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-CollectContacts")))
    {
        UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, TEXT("/Game/EnemyRadar/InitCave.InitCave"));
        if (!Blueprint || Blueprint->UbergraphPages.Num() != 1)
        {
            return 1;
        }
        UEdGraph* Graph = Blueprint->UbergraphPages[0];
        TArray<UK2Node_CallFunction*> Calls;
        Graph->GetNodesOfClass(Calls);
        UK2Node_CallFunction* Scan = nullptr;
        UK2Node_CallFunction* Read = nullptr;
        for (UK2Node_CallFunction* Existing : Calls)
        {
            const FName Name = Existing->FunctionReference.GetMemberName();
            if (Name == TEXT("ScanNearbyEnemies")) { Scan = Existing; }
            if (Name == TEXT("ReadRadarTarget")) { Read = Existing; }
        }
        if (!Scan || !Read)
        {
            UE_LOG(LogTemp, Error, TEXT("The radar refresh graph is missing its scanner or state reader"));
            return 1;
        }
        UEdGraphPin* ScanIn = Scan->FindPinChecked(UEdGraphSchema_K2::PN_Execute);
        UEdGraphPin* Player = Scan->FindPinChecked(TEXT("Player"));
        UEdGraphPin* Target = Read->FindPinChecked(TEXT("Target"));
        UEdGraphPin* StateOut = Read->FindPinChecked(TEXT("Attitude"));
        UEnum* AttitudeType = Cast<UEnum>(StateOut->PinType.PinSubCategoryObject.Get());
        if (!AttitudeType || ScanIn->LinkedTo.Num() != 1 || Player->LinkedTo.Num() != 1 || Target->LinkedTo.Num() != 1)
        {
            return 1;
        }
        UEdGraphPin* Refresh = ScanIn->LinkedTo[0];
        Player = Player->LinkedTo[0];
        Target = Target->LinkedTo[0];

        const FName HostileName(TEXT("HostileRadarTargets"));
        const FName FriendlyName(TEXT("FriendlyRadarTargets"));
        FEdGraphPinType TargetList;
        TargetList.PinCategory = UEdGraphSchema_K2::PC_Object;
        TargetList.PinSubCategoryObject = AActor::StaticClass();
        TargetList.ContainerType = EPinContainerType::Array;
        if (!FBlueprintEditorUtils::AddMemberVariable(Blueprint, HostileName, TargetList)
            || !FBlueprintEditorUtils::AddMemberVariable(Blueprint, FriendlyName, TargetList))
        {
            UE_LOG(LogTemp, Error, TEXT("Radar contact lists already exist; preserving the Blueprint"));
            return 1;
        }

        auto ArrayOperation = [&](const FName VariableName, const FName FunctionName, const int32 X, const int32 Y)
        {
            UK2Node_VariableGet* Getter = AddNode<UK2Node_VariableGet>(Graph, X - 180, Y + 130);
            Getter->VariableReference.SetSelfMember(VariableName);
            Getter->AllocateDefaultPins();
            UK2Node_CallArrayFunction* Node = AddNode<UK2Node_CallArrayFunction>(Graph, X, Y);
            Node->SetFromFunction(UKismetArrayLibrary::StaticClass()->FindFunctionByName(FunctionName));
            Node->AllocateDefaultPins();
            return Connect(Graph, Getter->FindPin(VariableName), Node->FindPin(TEXT("TargetArray"))) ? Node : nullptr;
        };

        UK2Node_CallArrayFunction* ClearHostile = ArrayOperation(HostileName, TEXT("Array_Clear"), 80, 1460);
        UK2Node_CallArrayFunction* ClearFriendly = ArrayOperation(FriendlyName, TEXT("Array_Clear"), 400, 1460);
        UK2Node_CallArrayFunction* AddHostile = ArrayOperation(HostileName, TEXT("Array_Add"), 2310, 900);
        UK2Node_CallArrayFunction* AddFriendly = ArrayOperation(FriendlyName, TEXT("Array_Add"), 2310, 1170);
        if (!ClearHostile || !ClearFriendly || !AddHostile || !AddFriendly)
        {
            return 1;
        }

        UK2Node_IfThenElse* IsReadable = AddNode<UK2Node_IfThenElse>(Graph, 1420, 900);
        IsReadable->AllocateDefaultPins();
        UK2Node_IfThenElse* IsDead = AddNode<UK2Node_IfThenElse>(Graph, 1630, 900);
        IsDead->AllocateDefaultPins();
        UK2Node_IfThenElse* IsInRange = AddNode<UK2Node_IfThenElse>(Graph, 1840, 900);
        IsInRange->AllocateDefaultPins();
        UK2Node_CallFunction* Distance = Call(Graph, AActor::StaticClass()->FindFunctionByName(TEXT("GetHorizontalDistanceTo")), 1470, 1120);
        UK2Node_CallFunction* Threshold = Call(Graph,
            UKismetMathLibrary::StaticClass()->FindFunctionByName(TEXT("LessEqual_FloatFloat")), 1720, 1120);
        Threshold->FindPinChecked(TEXT("B"))->DefaultValue = TEXT("1000.0");
        UK2Node_EnumEquality* IsHostile = AddNode<UK2Node_EnumEquality>(Graph, 2040, 1040);
        IsHostile->AllocateDefaultPins();
        UK2Node_EnumEquality* IsFriendly = AddNode<UK2Node_EnumEquality>(Graph, 2040, 1310);
        IsFriendly->AllocateDefaultPins();
        if (!Connect(Graph, StateOut, IsHostile->FindPin(TEXT("A")))
            || !Connect(Graph, StateOut, IsFriendly->FindPin(TEXT("A"))))
        {
            return 1;
        }
        IsHostile->FindPinChecked(TEXT("B"))->DefaultValue = TEXT("Hostile");
        IsFriendly->FindPinChecked(TEXT("B"))->DefaultValue = TEXT("Friendly");
        UK2Node_IfThenElse* HostileBranch = AddNode<UK2Node_IfThenElse>(Graph, 2190, 900);
        HostileBranch->AllocateDefaultPins();
        UK2Node_IfThenElse* FriendlyBranch = AddNode<UK2Node_IfThenElse>(Graph, 2190, 1170);
        FriendlyBranch->AllocateDefaultPins();
        AddHostile->NodePosX += 300;
        AddFriendly->NodePosX += 300;

        ScanIn->BreakAllPinLinks();
        const FName Then = UEdGraphSchema_K2::PN_Then;
        const FName Execute = UEdGraphSchema_K2::PN_Execute;
        if (!Connect(Graph, Refresh, ClearHostile->FindPin(Execute))
            || !Connect(Graph, ClearHostile->FindPin(Then), ClearFriendly->FindPin(Execute))
            || !Connect(Graph, ClearFriendly->FindPin(Then), ScanIn)
            || !Connect(Graph, Read->FindPin(Then), IsReadable->FindPin(Execute))
            || !Connect(Graph, Read->FindPin(TEXT("Read")), IsReadable->GetConditionPin())
            || !Connect(Graph, IsReadable->GetThenPin(), IsDead->FindPin(Execute))
            || !Connect(Graph, Read->FindPin(TEXT("Dead")), IsDead->GetConditionPin())
            || !Connect(Graph, IsDead->GetElsePin(), IsInRange->FindPin(Execute))
            || !Connect(Graph, Player, Distance->FindPin(UEdGraphSchema_K2::PN_Self))
            || !Connect(Graph, Target, Distance->FindPin(TEXT("OtherActor")))
            || !Connect(Graph, Distance->GetReturnValuePin(), Threshold->FindPin(TEXT("A")))
            || !Connect(Graph, Threshold->GetReturnValuePin(), IsInRange->GetConditionPin())
            || !Connect(Graph, IsInRange->GetThenPin(), HostileBranch->FindPin(Execute))
            || !Connect(Graph, IsHostile->FindPin(UEdGraphSchema_K2::PN_ReturnValue), HostileBranch->GetConditionPin())
            || !Connect(Graph, HostileBranch->GetThenPin(), AddHostile->FindPin(Execute))
            || !Connect(Graph, HostileBranch->GetElsePin(), FriendlyBranch->FindPin(Execute))
            || !Connect(Graph, IsFriendly->FindPin(UEdGraphSchema_K2::PN_ReturnValue), FriendlyBranch->GetConditionPin())
            || !Connect(Graph, FriendlyBranch->GetThenPin(), AddFriendly->FindPin(Execute))
            || !Connect(Graph, Target, AddHostile->FindPin(TEXT("NewItem")))
            || !Connect(Graph, Target, AddFriendly->FindPin(TEXT("NewItem"))))
        {
            return 1;
        }

        Blueprint->Status = BS_Dirty;
        FKismetEditorUtilities::CompileBlueprint(Blueprint);
        if (Blueprint->Status == BS_Error)
        {
            return 1;
        }
        UPackage* Package = Blueprint->GetOutermost();
        const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        Package->MarkPackageDirty();
        return UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-WireRefresh")))
    {
        UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, TEXT("/Game/EnemyRadar/InitCave.InitCave"));
        UBlueprint* Macros = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
        UClass* Scanner = LoadObject<UClass>(nullptr, TEXT("/Game/EnemyRadar/BP_RadarScanner.BP_RadarScanner_C"));
        UClass* State = LoadObject<UClass>(nullptr, TEXT("/Game/EnemyRadar/BP_RadarTargetState.BP_RadarTargetState_C"));
        UClass* Pawn = LoadObject<UClass>(nullptr, TEXT("/Script/FSD.FSDPawn"));
        if (!Blueprint || Blueprint->UbergraphPages.Num() != 1 || !Macros || !Scanner || !State || !Pawn)
        {
            UE_LOG(LogTemp, Error, TEXT("Missing the radar entry asset or one of its graph dependencies"));
            return 1;
        }

        UEdGraph* Graph = Blueprint->UbergraphPages[0];
        UEdGraph* LoopGraph = nullptr;
        for (UEdGraph* Macro : Macros->MacroGraphs)
        {
            if (Macro && Macro->GetFName() == TEXT("ForEachLoop"))
            {
                LoopGraph = Macro;
                break;
            }
        }
        TArray<UK2Node_CustomEvent*> Events;
        Graph->GetNodesOfClass(Events);
        for (const UK2Node_CustomEvent* Event : Events)
        {
            if (Event->CustomFunctionName == TEXT("RefreshRadarTargets"))
            {
                UE_LOG(LogTemp, Error, TEXT("Radar refresh is already wired; preserving the Blueprint"));
                return 1;
            }
        }

        UK2Node_CallFunction* StartAfter = nullptr;
        TArray<UK2Node_CallFunction*> Calls;
        Graph->GetNodesOfClass(Calls);
        for (UK2Node_CallFunction* Existing : Calls)
        {
            if (Existing->FunctionReference.GetMemberName() == TEXT("PlaySound2D"))
            {
                StartAfter = Existing;
                break;
            }
        }
        UFunction* TimerFn = UKismetSystemLibrary::StaticClass()->FindFunctionByName(TEXT("K2_SetTimer"));
        UFunction* PlayerFn = UGameplayStatics::StaticClass()->FindFunctionByName(TEXT("GetPlayerPawn"));
        UFunction* ScanFn = Scanner->FindFunctionByName(TEXT("ScanNearbyEnemies"));
        UFunction* ReadFn = State->FindFunctionByName(TEXT("ReadRadarTarget"));
        if (!StartAfter || !LoopGraph || !TimerFn || !PlayerFn || !ScanFn || !ReadFn)
        {
            UE_LOG(LogTemp, Error, TEXT("Radar refresh could not resolve its timer, loop or Blueprint functions"));
            return 1;
        }
        UEdGraphPin* StartPin = StartAfter->FindPinChecked(UEdGraphSchema_K2::PN_Then);
        if (StartPin->LinkedTo.Num() != 0)
        {
            UE_LOG(LogTemp, Error, TEXT("The mission startup already has a follow-up action; preserving it"));
            return 1;
        }

        UK2Node_CallFunction* Timer = Call(Graph, TimerFn, StartAfter->NodePosX + 390, StartAfter->NodePosY);
        Timer->FindPinChecked(TEXT("FunctionName"))->DefaultValue = TEXT("RefreshRadarTargets");
        Timer->FindPinChecked(TEXT("Time"))->DefaultValue = TEXT("0.25");
        Timer->FindPinChecked(TEXT("bLooping"))->DefaultValue = TEXT("true");
        UK2Node_CustomEvent* Refresh = AddNode<UK2Node_CustomEvent>(Graph, 0, 900);
        Refresh->CustomFunctionName = TEXT("RefreshRadarTargets");
        Refresh->AllocateDefaultPins();
        UK2Node_CallFunction* Player = Call(Graph, PlayerFn, 0, 1100);
        UK2Node_CallFunction* Scan = Call(Graph, ScanFn, 340, 900);
        UK2Node_MacroInstance* Loop = AddNode<UK2Node_MacroInstance>(Graph, 690, 900);
        Loop->SetMacroGraph(LoopGraph);
        Loop->AllocateDefaultPins();
        UK2Node_DynamicCast* Cast = AddNode<UK2Node_DynamicCast>(Graph, 690, 1130);
        Cast->TargetType = Pawn;
        Cast->AllocateDefaultPins();
        Cast->SetPurity(true);
        UK2Node_CallFunction* Read = Call(Graph, ReadFn, 1120, 900);

        if (!Connect(Graph, StartPin, Timer->FindPin(UEdGraphSchema_K2::PN_Execute))
            || !Connect(Graph, Refresh->FindPin(UEdGraphSchema_K2::PN_Then), Scan->FindPin(UEdGraphSchema_K2::PN_Execute))
            || !Connect(Graph, Player->GetReturnValuePin(), Scan->FindPin(TEXT("Player")))
            || !Connect(Graph, Scan->FindPin(UEdGraphSchema_K2::PN_Then), CastChecked<UEdGraphSchema_K2>(Graph->GetSchema())->FindExecutionPin(*Loop, EGPD_Input))
            || !Connect(Graph, Scan->FindPin(TEXT("Candidates")), Loop->FindPin(TEXT("Array")))
            || !Connect(Graph, Loop->FindPin(TEXT("Array Element")), Cast->GetCastSourcePin())
            || !Connect(Graph, Loop->FindPin(TEXT("LoopBody")), Read->FindPin(UEdGraphSchema_K2::PN_Execute))
            || !Connect(Graph, Cast->GetCastResultPin(), Read->FindPin(TEXT("Target"))))
        {
            return 1;
        }

        Blueprint->Status = BS_Dirty;
        FKismetEditorUtilities::CompileBlueprint(Blueprint);
        if (Blueprint->Status == BS_Error)
        {
            return 1;
        }
        UPackage* Package = Blueprint->GetOutermost();
        const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        Package->MarkPackageDirty();
        return UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    if (Params.Contains(TEXT("-CreateScanner")))
    {
        const FString Path = TEXT("/Game/EnemyRadar/BP_RadarScanner");
        const FString Filename = FPackageName::LongPackageNameToFilename(Path, FPackageName::GetAssetPackageExtension());
        if (FPaths::FileExists(Filename))
        {
            UE_LOG(LogTemp, Error, TEXT("Radar scanner already exists; preserving it"));
            return 1;
        }

        UClass* Enemy = LoadObject<UClass>(nullptr, TEXT("/Script/FSD.EnemyPawn"));
        UFunction* OverlapFn = UKismetSystemLibrary::StaticClass()->FindFunctionByName(TEXT("SphereOverlapActors"));
        UFunction* LocationFn = AActor::StaticClass()->FindFunctionByName(TEXT("K2_GetActorLocation"));
        UFunction* ValidFn = UKismetSystemLibrary::StaticClass()->FindFunctionByName(TEXT("IsValid"));
        if (!Enemy || !OverlapFn || !LocationFn || !ValidFn)
        {
            UE_LOG(LogTemp, Error, TEXT("Radar scanner could not resolve its engine or FSD types"));
            return 1;
        }

        UPackage* Package = CreatePackage(*Path);
        UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(UBlueprintFunctionLibrary::StaticClass(), Package,
            TEXT("BP_RadarScanner"), BPTYPE_FunctionLibrary, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
        UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("ScanNearbyEnemies"),
            UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
        FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Graph, true, nullptr);
        TArray<UK2Node_FunctionEntry*> Entries;
        Graph->GetNodesOfClass(Entries);
        if (Entries.Num() != 1)
        {
            return 1;
        }
        UK2Node_FunctionEntry* Entry = Entries[0];
        UK2Node_FunctionResult* Result = FBlueprintEditorUtils::FindOrCreateFunctionResultNode(Entry);
        Result->NodePosX = 1110;
        Entry->FindPinChecked(UEdGraphSchema_K2::PN_Then)->BreakAllPinLinks();

        FEdGraphPinType PlayerType;
        PlayerType.PinCategory = UEdGraphSchema_K2::PC_Object;
        PlayerType.PinSubCategoryObject = AActor::StaticClass();
        UEdGraphPin* Player = Entry->CreateUserDefinedPin(TEXT("Player"), PlayerType, EGPD_Output);
        UK2Node_CallFunction* Location = Call(Graph, LocationFn, 375, 300);
        UK2Node_CallFunction* Overlap = Call(Graph, OverlapFn, 730, 0);
        UK2Node_CallFunction* Valid = Call(Graph, ValidFn, 20, 190);
        UK2Node_IfThenElse* Branch = AddNode<UK2Node_IfThenElse>(Graph, 295, 0);
        Branch->AllocateDefaultPins();
        UK2Node_MakeArray* Channels = AddNode<UK2Node_MakeArray>(Graph, 375, 480);
        Channels->AllocateDefaultPins();
        Channels->AddInputPin();

        Overlap->FindPinChecked(TEXT("ActorClassFilter"))->DefaultObject = Enemy;
        Overlap->FindPinChecked(TEXT("SphereRadius"))->DefaultValue = TEXT("1000.0");
        UEdGraphPin* Actors = Overlap->FindPinChecked(TEXT("OutActors"));
        UEdGraphPin* Nearby = Result->CreateUserDefinedPin(TEXT("Candidates"), Actors->PinType, EGPD_Input);
        UK2Node_FunctionResult* Invalid = AddNode<UK2Node_FunctionResult>(Graph, 665, -190);
        Invalid->bIsEditable = true;
        Invalid->AllocateDefaultPins();
        Invalid->CreateUserDefinedPin(TEXT("Candidates"), Actors->PinType, EGPD_Input);

        if (!Connect(Graph, Entry->FindPin(UEdGraphSchema_K2::PN_Then), Branch->FindPin(UEdGraphSchema_K2::PN_Execute))
            || !Connect(Graph, Player, Valid->FindPin(TEXT("Object")))
            || !Connect(Graph, Valid->GetReturnValuePin(), Branch->GetConditionPin())
            || !Connect(Graph, Branch->GetElsePin(), Invalid->FindPin(UEdGraphSchema_K2::PN_Execute))
            || !Connect(Graph, Branch->GetThenPin(), Overlap->FindPin(UEdGraphSchema_K2::PN_Execute))
            || !Connect(Graph, Player, Location->FindPin(UEdGraphSchema_K2::PN_Self))
            || !Connect(Graph, Player, Overlap->FindPin(TEXT("WorldContextObject")))
            || !Connect(Graph, Location->GetReturnValuePin(), Overlap->FindPin(TEXT("SpherePos")))
            || !Connect(Graph, Channels->GetOutputPin(), Overlap->FindPin(TEXT("ObjectTypes")))
            || !Connect(Graph, Overlap->FindPin(UEdGraphSchema_K2::PN_Then), Result->FindPin(UEdGraphSchema_K2::PN_Execute))
            || !Connect(Graph, Actors, Nearby))
        {
            return 1;
        }
        const UEnum* ObjectTypes = StaticEnum<EObjectTypeQuery>();
        Channels->FindPinChecked(TEXT("[0]"))->DefaultValue =
            ObjectTypes->GetNameStringByValue(UEngineTypes::ConvertToObjectType(ECC_Pawn));
        Channels->FindPinChecked(TEXT("[1]"))->DefaultValue =
            ObjectTypes->GetNameStringByValue(UEngineTypes::ConvertToObjectType(ECC_WorldDynamic));

        Blueprint->Status = BS_Dirty;
        FKismetEditorUtilities::CompileBlueprint(Blueprint);
        if (Blueprint->Status == BS_Error)
        {
            return 1;
        }
        FAssetRegistryModule::AssetCreated(Blueprint);
        Package->MarkPackageDirty();
        return UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Filename) ? 0 : 1;
    }

    const FString PackageName = TEXT("/Game/EnemyRadar/BP_RadarTargetState");
    if (Params.Contains(TEXT("-Validate")))
    {
        UClass* Library = LoadObject<UClass>(nullptr, TEXT("/Game/EnemyRadar/BP_RadarTargetState.BP_RadarTargetState_C"));
        UClass* PawnType = LoadObject<UClass>(nullptr, TEXT("/Script/FSD.FSDPawn"));
        UFunction* Reader = Library ? Library->FindFunctionByName(TEXT("ReadRadarTarget")) : nullptr;
        FBoolProperty* ReadOutput = Reader ? FindFProperty<FBoolProperty>(Reader, TEXT("Read")) : nullptr;
        FObjectProperty* TargetInput = Reader ? FindFProperty<FObjectProperty>(Reader, TEXT("Target")) : nullptr;
        if (!ReadOutput || !TargetInput || !PawnType || !ReadOutput->HasAnyPropertyFlags(CPF_OutParm))
        {
            UE_LOG(LogTemp, Error, TEXT("Missing radar target state function or parameters"));
            return 1;
        }
        UObject* Samples[] = {nullptr, PawnType->GetDefaultObject()};
        for (UObject* Sample : Samples)
        {
            FStructOnScope Storage(Reader);
            uint8* Data = Storage.GetStructMemory();
            TargetInput->SetObjectPropertyValue_InContainer(Data, Sample);
            ReadOutput->SetPropertyValue_InContainer(Data, true);
            Library->GetDefaultObject()->ProcessEvent(Reader, Data);
            if (ReadOutput->GetPropertyValue_InContainer(Data))
            {
                UE_LOG(LogTemp, Error, TEXT("Radar target state accepted an unreadable target"));
                return 1;
            }
        }
        UE_LOG(LogTemp, Display, TEXT("Radar target state rejected null target and target without health"));
        return 0;
    }
    const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
    if (FPaths::FileExists(Filename))
    {
        UE_LOG(LogTemp, Error, TEXT("Radar target state Blueprint already exists; preserving it"));
        return 1;
    }

    UClass* Pawn = LoadObject<UClass>(nullptr, TEXT("/Script/FSD.FSDPawn"));
    UClass* Health = LoadObject<UClass>(nullptr, TEXT("/Script/FSD.HealthComponentBase"));
    UFunction* GetHealth = Pawn ? Pawn->FindFunctionByName(TEXT("GetHealthComponent")) : nullptr;
    UFunction* GetAttitude = Pawn ? Pawn->FindFunctionByName(TEXT("GetAttitude")) : nullptr;
    UFunction* IsDead = Health ? Health->FindFunctionByName(TEXT("IsDead")) : nullptr;
    UFunction* IsValid = UKismetSystemLibrary::StaticClass()->FindFunctionByName(TEXT("IsValid"));
    if (!GetHealth || !GetAttitude || !IsDead || !IsValid)
    {
        UE_LOG(LogTemp, Error, TEXT("Radar target functions were not found"));
        return 1;
    }

    UPackage* Package = CreatePackage(*PackageName);
    UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(UBlueprintFunctionLibrary::StaticClass(), Package,
        TEXT("BP_RadarTargetState"), BPTYPE_FunctionLibrary, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
    UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("ReadRadarTarget"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
    FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Graph, true, nullptr);
    TArray<UK2Node_FunctionEntry*> Entries;
    Graph->GetNodesOfClass(Entries);
    if (Entries.Num() != 1)
    {
        return 1;
    }
    UK2Node_FunctionEntry* Entry = Entries[0];
    UK2Node_FunctionResult* Result = FBlueprintEditorUtils::FindOrCreateFunctionResultNode(Entry);
    Result->NodePosX = 1200;

    FEdGraphPinType TargetType;
    TargetType.PinCategory = UEdGraphSchema_K2::PC_Object;
    TargetType.PinSubCategoryObject = Pawn;
    UEdGraphPin* Target = Entry->CreateUserDefinedPin(TEXT("Target"), TargetType, EGPD_Output);

    UK2Node_CallFunction* HealthCall = Call(Graph, GetHealth, 420, 420);
    UK2Node_CallFunction* AttitudeCall = Call(Graph, GetAttitude, 820, 420);
    UK2Node_CallFunction* DeadCall = Call(Graph, IsDead, 820, 220);
    UK2Node_CallFunction* ValidPawn = Call(Graph, IsValid, 20, 230);
    UK2Node_CallFunction* ValidHealth = Call(Graph, IsValid, 625, 320);
    UK2Node_IfThenElse* PawnBranch = AddNode<UK2Node_IfThenElse>(Graph, 220, 0);
    PawnBranch->AllocateDefaultPins();
    UK2Node_IfThenElse* HealthBranch = AddNode<UK2Node_IfThenElse>(Graph, 650, 0);
    HealthBranch->AllocateDefaultPins();

    FEdGraphPinType BoolType;
    BoolType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
    UEdGraphPin* Read = Result->CreateUserDefinedPin(TEXT("Read"), BoolType, EGPD_Input);
    Read->DefaultValue = TEXT("true");
    UEdGraphPin* Dead = Result->CreateUserDefinedPin(TEXT("Dead"), BoolType, EGPD_Input);
    UEdGraphPin* Attitude = Result->CreateUserDefinedPin(TEXT("Attitude"), AttitudeCall->GetReturnValuePin()->PinType, EGPD_Input);

    UK2Node_FunctionResult* Invalid = AddNode<UK2Node_FunctionResult>(Graph, 1000, -200);
    Invalid->bIsEditable = true;
    Invalid->AllocateDefaultPins();
    for (UEdGraphPin* Pin : {Read, Dead, Attitude})
    {
        UEdGraphPin* DefaultPin = Invalid->CreateUserDefinedPin(Pin->PinName, Pin->PinType, EGPD_Input);
        CastChecked<UEdGraphSchema_K2>(Graph->GetSchema())->SetPinAutogeneratedDefaultValueBasedOnType(DefaultPin);
    }
    Entry->FindPinChecked(UEdGraphSchema_K2::PN_Then)->BreakAllPinLinks();

    if (!Connect(Graph, Entry->FindPin(UEdGraphSchema_K2::PN_Then), PawnBranch->FindPin(UEdGraphSchema_K2::PN_Execute))
        || !Connect(Graph, Target, ValidPawn->FindPin(TEXT("Object")))
        || !Connect(Graph, ValidPawn->GetReturnValuePin(), PawnBranch->GetConditionPin())
        || !Connect(Graph, PawnBranch->GetElsePin(), Invalid->FindPin(UEdGraphSchema_K2::PN_Execute))
        || !Connect(Graph, PawnBranch->GetThenPin(), HealthBranch->FindPin(UEdGraphSchema_K2::PN_Execute))
        || !Connect(Graph, Target, HealthCall->FindPin(UEdGraphSchema_K2::PN_Self))
        || !Connect(Graph, HealthCall->GetReturnValuePin(), ValidHealth->FindPin(TEXT("Object")))
        || !Connect(Graph, ValidHealth->GetReturnValuePin(), HealthBranch->GetConditionPin())
        || !Connect(Graph, HealthBranch->GetElsePin(), Invalid->FindPin(UEdGraphSchema_K2::PN_Execute))
        || !Connect(Graph, HealthBranch->GetThenPin(), Result->FindPin(UEdGraphSchema_K2::PN_Execute))
        || !Connect(Graph, HealthCall->GetReturnValuePin(), DeadCall->FindPin(UEdGraphSchema_K2::PN_Self))
        || !Connect(Graph, DeadCall->GetReturnValuePin(), Dead)
        || !Connect(Graph, Target, AttitudeCall->FindPin(UEdGraphSchema_K2::PN_Self))
        || !Connect(Graph, AttitudeCall->GetReturnValuePin(), Attitude))
    {
        return 1;
    }

    Blueprint->Status = BS_Dirty;
    FKismetEditorUtilities::CompileBlueprint(Blueprint);
    if (Blueprint->Status == BS_Error)
    {
        UE_LOG(LogTemp, Error, TEXT("Radar target state Blueprint failed compilation"));
        return 1;
    }
    FAssetRegistryModule::AssetCreated(Blueprint);
    Package->MarkPackageDirty();
    const bool Saved = UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Filename);
    return Saved ? 0 : 1;
}
