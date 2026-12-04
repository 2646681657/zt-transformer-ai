#include "ElectromagneticEngine.h"
#include "GridSearchSpace.h"
#include "SchemeStore.h"
#include "DesignDatabase.h"
#include "SteelGradeSearch.h"
#include <QCoreApplication>
#include <QFile>
#include <cmath>
#include <cstdio>
int main(int argc,char **argv) {
 QCoreApplication app(argc,argv); ElectromagneticEngine engine;
 const QStringList keys={"coreWidthOffsets_mm","coreSheetCountAdjust","designAreaMode","unitIronLossMode","manualCoreLossPerKg_W","manualYokeLossPerKg_W","centerDistanceAllowance_mm","hvLayerInsulCalcFactor","hvMaxTurnsAdjust","hvAxialAllowance_mm","hvDuctLayerRule","impedanceOutputMode","impedanceCalibrationFactor","activePartHvWeightMode","thermalFormulaMode","lvThermalExtraMode","tankRimHighCapacity_mm","tankWallThicknessOverride_mm","tankBottomThicknessAdjust_mm","waveLongCountAdjust","oilTopCorrection_K"};
 int failures=0; auto check=[&](bool yes,const char *msg){if(!yes){std::fprintf(stderr,"FAIL %s\n",msg);++failures;}};
 {
  double loss=0.0;
  check(DesignDatabase::enterpriseSteelLossPerKg(QStringLiteral("23RK085"),1.055,loss)
        && std::abs(loss-0.2857)<1e-9,"enterprise unit iron loss interpolates between adjacent 50 Hz points");
  double enterpriseLoss=0.0;
  check(DesignDatabase::enterpriseSteelLossPerKg(QStringLiteral("18SQGD065"),1.5,loss)
        && DesignDatabase::enterpriseSteelLossPerKg(QStringLiteral("B18R065"),1.5,enterpriseLoss)
        && loss==enterpriseLoss,"default legacy grade resolves to confirmed enterprise grade");
  check(!DesignDatabase::enterpriseSteelLossPerKg(QStringLiteral("23RK085"),1.81,loss)
        && !DesignDatabase::enterpriseSteelLossPerKg(QStringLiteral("20R070"),1.5,loss),
        "enterprise curves reject out-of-range flux and unconfirmed aliases");
  using Supplier=DesignDatabase::SteelSupplier;
  const auto grades=DesignDatabase::enterpriseSteelGrades();
  check(grades.size()==11&&grades.contains(QStringLiteral("B18R065"))
        &&grades.contains(QStringLiteral("B20R070"))&&grades.contains(QStringLiteral("30Q130"))
        &&!grades.contains(QStringLiteral("18SQGD065"))&&!grades.contains(QStringLiteral("23R080")),
        "enterprise grade list contains the new workbook names only");
  check(CalcInput::thicknessFromSteelGrade(QStringLiteral("B18R065"))==0.18
        &&CalcInput::thicknessFromSteelGrade(QStringLiteral("B20R070"))==0.20,
        "enterprise B-prefixed grades derive their stock thickness");
  const auto inHouse=DesignDatabase::enterpriseSteelMaterial(QStringLiteral("B18R065"),Supplier::BaowuShougang,630);
  const auto privateSteel=DesignDatabase::enterpriseSteelMaterial(QStringLiteral("B18R065"),Supplier::Private,400);
  const auto legacyDefault=DesignDatabase::enterpriseSteelMaterial(QStringLiteral("18SQGD065"),Supplier::BaowuShougang,630);
  check(inHouse && inHouse->stackFactor==0.95 && inHouse->pricePerKg==13.4 && inHouse->craftFactor==1.27
        && privateSteel && privateSteel->pricePerKg==12.8 && privateSteel->craftFactor==1.34
        && legacyDefault && legacyDefault->stackFactor==0.95 && legacyDefault->pricePerKg==13.4
        && legacyDefault->craftFactor==1.27,
        "enterprise material selects supplier, price and capacity band");
  const auto gap=DesignDatabase::enterpriseSteelMaterial(QStringLiteral("B18R065"),Supplier::Private,565);
  const auto unavailable=DesignDatabase::enterpriseSteelMaterial(QStringLiteral("30Q120"),Supplier::BaowuShougang,630);
  check(gap && gap->craftFactor && std::abs(*gap->craftFactor-1.33)<1e-10
        && unavailable && !unavailable->craftFactor,
        "capacity gaps interpolate between band boundaries; slash entries stay unavailable");
  CalcInput input;
  input.steelGrade=QStringLiteral("18SQGD065");
  CalcResult result;
  check(engine.calcElectromagnetic(input,result,true)
        &&result.core.coreLossCraftCoef==1.32&&result.core.yokeLossCraftCoef==1.32
        &&result.cost.steelPricePerKg==12.8,
        "default calculation uses enterprise private supplier coefficients and price");
  double expectedLoss=0;
  check(DesignDatabase::enterpriseSteelLossPerKg(input.steelGrade,result.core.fluxDensity_coreActual_T,expectedLoss)
        &&std::abs(result.core.coreLossPerKg_W-expectedLoss)<1e-9,
        "default core unit loss follows enterprise curve");
  input.steelGrade=QStringLiteral("B18R065");
  const double designFlux=result.core.fluxDensity_core_T;
  const auto baselineCurrent=result.core.noLoadCurrent_pct;
  check(engine.calcElectromagnetic(input,result)
        &&result.core.fluxDensity_core_T==designFlux&&result.core.noLoadCurrent_pct==baselineCurrent,
        "legacy name and enterprise name use the same magnetization curve");
  check(result.core.magCapacity_vaPerKg==0.872 && result.core.noLoadCurrent_pct==0.30,
        "default 630 kVA uses enterprise magnetization data");
  double magnetization=0.0;
  auto &database=DesignDatabase::instance();
  check(database.steelMagnetizationPerKgInterp(input.steelGrade,1.70,magnetization)
        && !database.steelMagnetizationPerKgInterp(input.steelGrade,1.701,magnetization),
        "empty enterprise rows above 1.70 T never reuse an old curve");
  QString canonical;
  check(steelGradeSearchError(DesignDatabase::instance(),QStringLiteral("18SQGD065"),&canonical).isEmpty()
        &&canonical==QStringLiteral("B18R065"),"legacy search selection resolves to its enterprise name");
  for (const auto &removed : {"20R070", "23R080", "27RK090", "27ZH100"}) {
   const auto grade = QString::fromLatin1(removed);
   CalcInput oldInput = input;
   oldInput.steelGrade = grade;
   CalcResult oldResult;
   check(!database.steelGradeChoices().contains(grade) && !database.steelGradeExists(grade)
         && !steelGradeSearchError(database,grade).isEmpty()
         && !engine.calcElectromagnetic(oldInput,oldResult),
         "removed grades are absent from choices, calculation and optimization");
  }
  auto newMaterial=input;newMaterial.steelGrade=QStringLiteral("B20R070");
  check(engine.calcElectromagnetic(newMaterial,result)
        && steelGradeSearchError(database,newMaterial.steelGrade).isEmpty(),
        "B20R070 can now calculate and participate in search");
  for (const auto &boundary : {qMakePair(1.499999, 1.0), qMakePair(1.5, 3.0), qMakePair(1.500001, 3.0)}) {
   auto roundingCase = newMaterial;
   roundingCase.coreHalfStackOverrides_mm[12] = boundary.first;
   CalcResult roundingResult;
   const bool valid = engine.calcElectromagnetic(roundingCase, roundingResult, true);
   const auto sheets = roundingResult.calculationSheetDetails.value(QStringLiteral("CoreSheetCount13")).first;
   check(valid && sheets == boundary.second,
         "0.20 mm supplemental-sheet rounding matches Excel at and around the half-integer boundary");
   if (valid) std::printf("B20R070 stack %.6f mm: %.0f sheets, core %.0f kg, P0 %.0f W\n",
                         boundary.first, sheets, roundingResult.core.coreWeight_kg, roundingResult.core.noLoadLoss_W);
  }
  auto missingMaterial=input;missingMaterial.steelGrade=QStringLiteral("30Q130");
  check(!engine.calcElectromagnetic(missingMaterial,result)
        &&result.error.contains(QStringLiteral("工艺系数")),"VA/kg does not substitute missing process data");
  input.useCustomSteelPrice=true;input.steelPricePerKg=15.5;input.steelPriceGrade=input.steelGrade;
  check(engine.calcElectromagnetic(input,result)&&result.cost.steelPricePerKg==15.5,
        "custom price retains priority over private supplier default");
  CalcInput baowu;
  baowu.useBaowuSteel = true;
  auto reopened = SchemeStore::fromJson(SchemeStore::toJson(baowu));
  const OptimizationSettings baowuSettings;
  const GridSearchSpace baowuSearch(reopened, baowuSettings);
  check(reopened.useBaowuSteel
        && engine.calcElectromagnetic(baowuSearch.inputFor(GridSearchSpace::Point{}), result)
        && result.core.coreLossCraftCoef==1.27 && result.core.yokeLossCraftCoef==1.27
        && result.cost.steelPricePerKg==13.4, "saved supplier reaches optimization and sets the Baowu defaults");
  baowu.useCustomSteelPrice=true; baowu.steelPricePerKg=15.5; baowu.steelPriceGrade=baowu.steelGrade;
  check(engine.calcElectromagnetic(baowu,result)&&result.cost.steelPricePerKg==15.5
        &&result.core.coreLossCraftCoef==1.27,"manual quote keeps priority for Baowu");
  baowu.useCustomSteelPrice=false; baowu.steelGrade=QStringLiteral("30Q120");
  check(engine.calcElectromagnetic(baowu,result)&&result.core.coreLossCraftCoef==1.15
        &&result.cost.steelPricePerKg==8.5,"a slash in the Baowu coefficient falls back to private supplier");
 }
 {
  CalcInput input;
  CoreResult core;
  QString error;
  check(engine.previewCoreGeometry(input,core,error)&&core.widths_mm.value(0)==165
        &&core.widths_mm.value(11)==80&&core.stacks_mm.value(0)==71,
        "170 mm uses enterprise widths and recalculates stack");
  input.coreDiameter_mm=240;input.coreStraight_mm=201;input.ellipseAngle_deg=16;
  check(engine.previewCoreGeometry(input,core,error)&&core.widths_mm.value(0)==235
        &&core.widths_mm.value(14)==80&&core.stacks_mm.value(0)==128
        &&core.stacks_mm.value(11)==4&&core.stacks_mm.value(12)==1.5
        &&core.stacks_mm.value(13)==2&&core.stacks_mm.value(14)==12,
        "240 mm includes all fifteen stages and accounts for manual process stacks");
  input.coreDiameter_mm=242;
  check(engine.previewCoreGeometry(input,core,error)&&core.widths_mm.value(0)==237,
        "diameters between enterprise rows interpolate each active width");
  QVector<double> widths;
  check(DesignDatabase::ellipseCoreWidths(172.5,widths)&&widths.value(0)==168,
        "interpolated half-millimetre rounds up");
  check(DesignDatabase::ellipseCoreWidths(72.5,widths)&&widths.value(5)==0
        &&DesignDatabase::ellipseCoreWidths(75,widths)&&widths.value(5)==40,
        "a zero endpoint keeps the stage inactive at intermediate diameters");
  input.coreDiameter_mm=366;
  check(!engine.previewCoreGeometry(input,core,error),"diameters beyond enterprise coverage are rejected");
  input.coreDiameter_mm=70;input.coreStraight_mm=40;input.ellipseAngle_deg=18;
  check(engine.previewCoreGeometry(input,core,error)&&core.widths_mm.value(5)==0
        &&core.stacks_mm.value(5)==0&&core.stacks_mm.value(12)==0,
        "unused enterprise stages contribute no thickness");
 }
 auto equal=[&](const CalcResult&a,const CalcResult&b){return a.core.coreArea_cm2==b.core.coreArea_cm2&&a.core.coreWeight_kg==b.core.coreWeight_kg&&a.core.noLoadLoss_W==b.core.noLoadLoss_W&&a.winding.loadLoss_W==b.winding.loadLoss_W&&a.impedance.impedance_pct==b.impedance.impedance_pct&&a.thermal.oilTopRise_K==b.thermal.oilTopRise_K&&a.cost.materialCost==b.cost.materialCost;};
 for(const auto &file:{QString(),QString(":/templates/startup_schemes.json")}) {
  QJsonArray cases; if(file.isEmpty())cases.append(QJsonObject{{"input",SchemeStore::toJson(CalcInput{})}});else{QFile f(file);check(f.open(QIODevice::ReadOnly),"open presets");cases=QJsonDocument::fromJson(f.readAll()).array();}
  for(const auto &v:cases){auto original=v.toObject()["input"].toObject();auto clean=original;for(const auto &k:keys)clean.remove(k);
   CalcResult expected;check(engine.calcElectromagnetic(SchemeStore::fromJson(clean),expected,true),"default-rule case calculates");
   if(file.isEmpty())check(expected.core.coreWeight_kg==879&&expected.core.noLoadLoss_W==575&&expected.winding.loadLoss_W==5206&&expected.impedance.impedance_pct==6.93&&expected.cost.materialCost==58295,"built-in default with enterprise steel widths and private supplier material data");
   for(const auto &k:keys){auto one=clean;one[k]=9999;CalcResult n;check(engine.calcElectromagnetic(SchemeStore::fromJson(one),n)&&equal(expected,n),"individual numeric override ignored");}
   auto dirty=original;for(const auto &k:keys)dirty[k]=QJsonValue("obsolete garbage");
   CalcResult actual;const auto loaded=SchemeStore::fromJson(dirty);check(engine.calcElectromagnetic(loaded,actual,true),"obsolete malformed overrides ignored");check(equal(expected,actual),"old overrides cannot affect calculations");
   auto saved=SchemeStore::toJson(loaded);for(const auto &k:keys)check(!saved.contains(k),"deprecated tuning not persisted");
   auto changed=SchemeStore::fromJson(clean);changed.lvFoilThick_mm+=0.025;CalcResult next;check(engine.calcElectromagnetic(changed,next),"real design input calculates");check(!equal(expected,next),"real design input remains effective");
   std::printf("baseline %.2f kVA: core %.2f kg, area %.4f cm2, P0 %.2f Pk %.2f Z %.2f cost %.2f\n",loaded.capacity_kVA,expected.core.coreWeight_kg,expected.core.coreArea_cm2,expected.core.noLoadLoss_W,expected.winding.loadLoss_W,expected.impedance.impedance_pct,expected.cost.materialCost);
  }
 }
 CalcInput base;
 OptimizationSettings roundLimits;
 roundLimits.enhancedCoverage = true;
 roundLimits.expandCoverage = true;
 roundLimits.method = OptimizationSettings::MultiRound;
 roundLimits.maxFineRounds = 15;
 roundLimits.maxExpansionRounds = 15;
 roundLimits.combinationBudget = 10000000;
 check(roundLimits.validationError(base).isEmpty(), "fifteen fine and expansion rounds are accepted");
 roundLimits.maxFineRounds = 16;
 check(!roundLimits.validationError(base).isEmpty(), "sixteen fine rounds are rejected");
 roundLimits.maxFineRounds = 15;
 roundLimits.maxExpansionRounds = 16;
 check(!roundLimits.validationError(base).isEmpty(), "sixteen expansion rounds are rejected");
 base.hvLayerInsul_mm = 0.09;
 const OptimizationSettings settings;
 const GridSearchSpace space(base, settings);
 const CalcInput candidate = space.inputFor(GridSearchSpace::Point{});
 CalcInput savedEnterprise = base;
 savedEnterprise.useEnterpriseLayerInsulationLimit = true;
 const CalcInput reopened = SchemeStore::fromJson(SchemeStore::toJson(savedEnterprise));
 const GridSearchSpace restartedSpace(reopened, settings);
 const CalcInput restartedCandidate = restartedSpace.inputFor(GridSearchSpace::Point{});
 CalcResult directResult, candidateResult, reopenedResult, restartedResult;
 check(engine.calcElectromagnetic(base, directResult, true)
           && engine.calcElectromagnetic(candidate, candidateResult, true)
           && engine.calcElectromagnetic(reopened, reopenedResult, true)
           && engine.calcElectromagnetic(restartedCandidate, restartedResult, true),
       "insulation limit boundary cases calculate");
 check(directResult.calculationSheetDetails.value(QStringLiteral("X42")).first == 4,
       "direct calculation sizes insulation at 4900 V/mm");
 check(candidateResult.calculationSheetDetails.value(QStringLiteral("X42")).first == 4
           && restartedResult.calculationSheetDetails.value(QStringLiteral("X42")).first == 4,
       "new optimization sizes insulation at 4900 V/mm even from a 5300 V/mm scheme");
 check(reopenedResult.calculationSheetDetails.value(QStringLiteral("X42")).first == 3,
       "reopening a previously saved 5300 V/mm scheme preserves its insulation count");
 check(OilTransformerSearchRules::inputFailures(candidate).isEmpty()
           && OilTransformerSearchRules::resultFailures(candidate, candidateResult).isEmpty(),
       "default candidate meets the implemented enterprise rules");
 CalcInput foilWidthCase = candidate;
 foilWidthCase.lvConnectionBarWidthText = QStringLiteral("50");
 for (double boundary : {150.0, 1200.0}) {
     foilWidthCase.lvFoilWidth_mm = boundary;
     check(OilTransformerSearchRules::inputFailures(foilWidthCase).isEmpty(),
           "copper foil width endpoints are inclusive and independent of the connection bar");
 }
 foilWidthCase.lvFoilWidth_mm = 149.0;
 check(!OilTransformerSearchRules::inputFailures(foilWidthCase).isEmpty(),
       "copper foil below the enterprise minimum is rejected");
 CalcResult magneticBoundary = candidateResult;
 magneticBoundary.core.fluxDensity_core_T = 1.75;
 check(!OilTransformerSearchRules::resultFailures(candidate, magneticBoundary).isEmpty(),
       "the 1.75 T magnetic density ceiling is strict");
 CalcInput steelCase = base;
 steelCase.steelGrade = QStringLiteral("23RK080");
 const GridSearchSpace steelSpace(steelCase, settings);
 check(steelSpace.inputFor(GridSearchSpace::Point{}).stackFactor == 0.96,
       "optimization assigns the stacking factor for 0.23 mm steel");
 const QJsonObject adjustment{{"tankWallTrim_mm", 1}, {"tankBottomTrim_mm", -1},
                              {"phaseClearanceTrim_mm", 1}, {"wavePitch_mm", 42}};
 const CalcInput trimmed = SchemeStore::fromJson(adjustment);
 const CalcInput roundTripped = SchemeStore::fromJson(SchemeStore::toJson(trimmed));
 CalcResult beforeTrim, afterTrim, pitchOnly;
 CalcInput pitchInput;
 pitchInput.wavePitch_mm = 42;
 check(engine.calcElectromagnetic(CalcInput{}, beforeTrim, true)
           && engine.calcElectromagnetic(pitchInput, pitchOnly, true)
           && engine.calcElectromagnetic(roundTripped, afterTrim, true),
       "dimensions calculate before and after saved manual adjustment");
 const auto detail = [](const CalcResult &r, const char *address) {
     return r.calculationSheetDetails.value(QString::fromLatin1(address)).first;
 };
 check(detail(afterTrim, "C14") == detail(beforeTrim, "C14") + 1
           && detail(afterTrim, "C15") == detail(beforeTrim, "C15") - 1
           && detail(afterTrim, "D14") > detail(pitchOnly, "D14")
           && detail(afterTrim, "D15") < detail(pitchOnly, "D15"),
       "tank wall and bottom adjustments drive their component weights");
 check(detail(afterTrim, "B48") == detail(beforeTrim, "B48") + 1
           && afterTrim.mass.centerDistance_mm == beforeTrim.mass.centerDistance_mm + 1
           && afterTrim.mass.tankLength_mm == beforeTrim.mass.tankLength_mm + 2,
       "phase clearance adjustment propagates through center distance to tank length");
 check(afterTrim.oilExpansion.longSideCount != beforeTrim.oilExpansion.longSideCount,
       "wave pitch drives the number of corrugations");
 CalcInput shiftedUpstream = roundTripped;
 shiftedUpstream.coreDiameter_mm += 5;
 CalcInput shiftedBaseline = pitchInput;
 shiftedBaseline.coreDiameter_mm += 5;
 CalcResult shifted, shiftedPlain;
 check(engine.calcElectromagnetic(shiftedUpstream, shifted, true)
           && engine.calcElectromagnetic(shiftedBaseline, shiftedPlain, true)
           && detail(shifted, "B48") == detail(shiftedPlain, "B48") + 1,
       "phase clearance adjustment follows the updated default formula");
 QJsonObject invalidAdjustment = adjustment;
 invalidAdjustment["tankWallTrim_mm"] = -4;
 CalcResult invalid;
 check(!engine.calcElectromagnetic(SchemeStore::fromJson(invalidAdjustment), invalid),
       "zero tank wall thickness is rejected");
 const QJsonObject windingTrims{{"maxTap", 1}, {"minTap", -1},
                                {"hvDuctLayers", QJsonArray{1, 0, 0, 0, 0}},
                                {"lvDuctTurns", QJsonArray{1, 0, 0, 0, 0}}};
 const auto windingInput = SchemeStore::fromJson(QJsonObject{{"windingTrims", windingTrims}});
 CalcResult windingTrimmed;
 check(engine.calcElectromagnetic(SchemeStore::fromJson(SchemeStore::toJson(windingInput)),
                                  windingTrimmed, true),
       "winding adjustments calculate after saving and reopening");
 check(windingTrimmed.winding.hvTurnsMax == beforeTrim.winding.hvTurnsMax + 1
           && windingTrimmed.winding.hvTurnsMin == beforeTrim.winding.hvTurnsMin - 1
           && windingTrimmed.winding.hvTurnsRated == beforeTrim.winding.hvTurnsRated,
       "tap adjustments preserve the rated turn count");
 check(windingTrimmed.winding.ductLayerIdx[0] == beforeTrim.winding.ductLayerIdx[0] + 1
           && detail(windingTrimmed, "Z35") == detail(beforeTrim, "Z35") - 1
           && detail(windingTrimmed, "AF10") == detail(beforeTrim, "AF10") + 1
           && detail(windingTrimmed, "AK10") == detail(beforeTrim, "AK10") - 1
           && windingTrimmed.impedance.impedance_pct != beforeTrim.impedance.impedance_pct,
       "duct assignments update the remaining layers, turns and impedance");
 auto badTrims = windingTrims;
 badTrims["hvDuctLayers"] = QJsonArray{15, 0, 0, 0, 0};
 check(!engine.calcElectromagnetic(SchemeStore::fromJson(QJsonObject{{"windingTrims", badTrims}}), invalid),
       "duct layers cannot consume all high voltage layers");
 badTrims = windingTrims;
 badTrims["lvDuctTurns"] = QJsonArray{30, 0, 0, 0, 0};
 check(!engine.calcElectromagnetic(SchemeStore::fromJson(QJsonObject{{"windingTrims", badTrims}}), invalid),
       "low voltage segment adjustments must leave turns for the final segment");
 const QJsonObject finalTrims{{"impedanceKxTrim", 0.03}, {"tankRimTrim_mm", 10},
                              {"hvLayerInsul_mm", 0.0968}};
 const auto finalInputs = SchemeStore::fromJson(SchemeStore::toJson(SchemeStore::fromJson(finalTrims)));
 CalcResult finalTrimmed, insulationOnly;
 CalcInput insulationInput;
 insulationInput.hvLayerInsul_mm = 0.0968;
 check(engine.calcElectromagnetic(finalInputs, finalTrimmed, true)
           && engine.calcElectromagnetic(insulationInput, insulationOnly, true),
       "saved Kx, rim and insulation adjustments calculate");
 check(std::abs(finalTrimmed.impedance.kx - insulationOnly.impedance.kx - 0.03) < 1e-9
           && finalTrimmed.impedance.impedance_pct > insulationOnly.impedance.impedance_pct,
       "Kx adjustment drives impedance");
 check(detail(finalTrimmed, "Q22") == detail(insulationOnly, "Q22") + 10
           && detail(finalTrimmed, "Q26") == detail(insulationOnly, "Q26") - 10
           && detail(finalTrimmed, "D14") < detail(insulationOnly, "D14"),
       "rim adjustment drives the section sketch and tank wall mass");
 check(detail(finalTrimmed, "W25") != detail(beforeTrim, "W25"),
       "insulation thickness updates the resulting layer insulation stack");
 auto badFinalTrims = finalTrims;
 badFinalTrims["impedanceKxTrim"] = -2;
 check(!engine.calcElectromagnetic(SchemeStore::fromJson(badFinalTrims), invalid),
       "a nonpositive Kx is rejected");
 badFinalTrims = finalTrims;
 badFinalTrims["tankRimTrim_mm"] = 400;
 check(!engine.calcElectromagnetic(SchemeStore::fromJson(badFinalTrims), invalid),
       "the total rim and corrugation height cannot exceed the tank height");
 const QJsonObject manualValues{{"tankRimOverride_mm", 80}, {"impedanceKxOverride", 1.03}};
 auto manual = SchemeStore::fromJson(SchemeStore::toJson(SchemeStore::fromJson(manualValues)));
 CalcResult manualResult;
 check(engine.calcElectromagnetic(manual, manualResult, true)
           && detail(manualResult, "Q22") == 80 && manualResult.impedance.kx == 1.03
           && detail(manualResult, "Q32") == 1.01,
       "manual actual values survive save and drive calculation");
 auto zeroKx = manual;
 zeroKx.impedanceKxOverride = 0;
 CalcResult zeroKxResult;
 check(engine.calcElectromagnetic(zeroKx, zeroKxResult, true)
           && zeroKxResult.impedance.kx == 1.01 && zeroKxResult.impedance.impedance_pct == 6.93,
       "zero Kx override must use the original formula");
 manual.mainDuctWidth_mm += 3;
 check(engine.calcElectromagnetic(manual, manualResult, true)
           && detail(manualResult, "Q22") == 80 && manualResult.impedance.kx == 1.03,
       "manual actual values stay fixed when upstream geometry changes");
 const QJsonObject customLamination{
     {"coreWidthOverrides_mm", QJsonArray{181}},
     {"coreHalfStackOverrides_mm", QJsonArray{31}}
 };
 const auto editedCore = SchemeStore::fromJson(SchemeStore::toJson(SchemeStore::fromJson(customLamination)));
 CalcResult automaticCore, changedCore;
 check(engine.calcElectromagnetic(CalcInput{}, automaticCore, true), "automatic core calculates");
 const bool editedCoreValid = engine.calcElectromagnetic(editedCore, changedCore, true);
 if (!editedCoreValid) std::fprintf(stderr, "Manual lamination validation: %s\n", qPrintable(changedCore.error));
 check(editedCoreValid
           && changedCore.core.widths_mm == automaticCore.core.widths_mm && changedCore.core.stacks_mm.value(0) == 31
           && changedCore.core.stacks_mm.value(1) == automaticCore.core.stacks_mm.value(0)
                + automaticCore.core.stacks_mm.value(1) - 31
           && changedCore.core.coreArea_cm2 != automaticCore.core.coreArea_cm2
           && changedCore.core.coreWeight_kg != automaticCore.core.coreWeight_kg,
       "legacy width edits are ignored while the half-stack override drives geometry and weight");
 check(!SchemeStore::toJson(editedCore).contains(QStringLiteral("coreWidthOverrides_mm")),
       "legacy width edits are omitted from new saves");
 check(editedCoreValid
           && changedCore.core.noLoadLoss_W != automaticCore.core.noLoadLoss_W
           && changedCore.cost.materialCost != automaticCore.cost.materialCost,
       "manual stack changes propagate to iron losses and total material cost");
 std::printf("stack override 31 mm: area %.4f -> %.4f cm2, core %.0f -> %.0f kg, P0 %.0f -> %.0f W, cost %.0f -> %.0f yuan\n",
             automaticCore.core.coreArea_cm2, changedCore.core.coreArea_cm2,
             automaticCore.core.coreWeight_kg, changedCore.core.coreWeight_kg,
             automaticCore.core.noLoadLoss_W, changedCore.core.noLoadLoss_W,
             automaticCore.cost.materialCost, changedCore.cost.materialCost);
 for (int stage = 0; stage < CalcInput::coreLaminationStages; ++stage) {
     CalcInput edit;
     const double original = automaticCore.core.stacks_mm.value(stage);
     const double replacement = std::max(0.0, original - 0.5);
     edit.coreHalfStackOverrides_mm[stage] = replacement;
     const auto restored = SchemeStore::fromJson(SchemeStore::toJson(edit));
     check(restored.coreHalfStackOverrides_mm[stage] == replacement,
           "each active stage preserves fractional and zero overrides after saving");
     CoreResult preview;
     QString error;
     const bool valid = engine.previewCoreGeometry(restored, preview, error);
     if (!valid) std::fprintf(stderr, "stage %d override %.4f: %s\n", stage + 1, replacement, qPrintable(error));
     check(valid && preview.stacks_mm.value(stage) == replacement,
           "each active stage uses the restored actual half-stack value");
     edit.coreHalfStackOverrides_mm[stage].reset();
     CalcResult reset;
     check(engine.calcElectromagnetic(SchemeStore::fromJson(SchemeStore::toJson(edit)), reset)
               && equal(reset, automaticCore),
           "clearing each active stage restores the complete automatic result");
 }
 CalcResult impossibleCore;
 check(!engine.calcElectromagnetic(SchemeStore::fromJson(
           QJsonObject{{"coreHalfStackOverrides_mm", QJsonArray{1000}}}), impossibleCore, true),
       "an oversized manual stack must fail before downstream use");
 check(engine.calcElectromagnetic(SchemeStore::fromJson(
           QJsonObject{{"coreWidthOverrides_mm", QJsonArray{180, 185}}}), impossibleCore, true)
           && impossibleCore.core.widths_mm == automaticCore.core.widths_mm,
       "previously invalid width overrides cannot affect the current calculation");
 CalcInput zeroStack;
 zeroStack.coreHalfStackOverrides_mm[11] = 0.0;
 CalcResult disabledStage;
 check(engine.calcElectromagnetic(zeroStack, disabledStage, true)
       && disabledStage.core.stacks_mm.value(11) == 0.0
       && detail(disabledStage, "CoreSheetCount12") == 0.0,
       "explicit zero overrides fixed supplemental sheet-count adjustments");
 return failures?1:0;
}
