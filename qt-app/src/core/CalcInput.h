#ifndef CALCINPUT_H
#define CALCINPUT_H
// 电磁计算输入（设计变量）：与 SB20 计算单的手工输入项一一对应
// 默认值即 SB20-M-630-10 计算单的取值，可作为寻优变量空间

#include <QString>
#include <QRegularExpression>
#include <QVector>
#include <array>
#include <cmath>
#include <optional>
#include "PerformanceCriteria.h"
#include "MaterialPrices.h"
#include "CraftConstraints.h"
#include "StructureConfig.h"

struct WindingTrims {
    int maxTap = 0;
    int minTap = 0;
    std::array<int, 5> hvDuctLayers{};
    std::array<int, 5> lvDuctTurns{};
};

struct CalcInput {
    CraftConstraints craftConstraints; // Frozen user manufacturing evidence, persisted for recalculation.
    // 持久化/校核元数据，不参与电磁实际值公式。
    bool hasPerformanceCriteria = false;
    TransformerParams performanceCriteria;
    static QString canonicalSteelGrade(const QString &grade)
    {
        const auto value = grade.trimmed().toUpper();
        return value == QStringLiteral("18SQGD065") ? QStringLiteral("B18R065") : value;
    }

    // 牌号的首组两位数字表示硅钢片厚度的百分之一毫米。
    static double thicknessFromSteelGrade(const QString &grade)
    {
        const auto value = grade.trimmed().toUpper();
        const int offset = value == QStringLiteral("B18R065") || value == QStringLiteral("B20R070") ? 1 : 0;
        static const QRegularExpression pattern(QStringLiteral("^[0-9]{2}[A-Z0-9]+$"));
        const auto code = value.mid(offset);
        return pattern.match(code).hasMatch() ? code.left(2).toInt() / 100.0 : 0.0;
    }

    // ---- 额定值 ----
    double capacity_kVA = 630.0;      // H1 容量
    double hvRated_kV = 10.0;         // J1 高压
    double lvRated_kV = 0.4;          // L1 低压
    int hvTapPlusSteps = 2;           // 正向调压级数
    int hvTapMinusSteps = 2;          // 负向调压级数（存正数，显示为 -2）
    double hvTapStep_pct = 2.5;       // 每级调压电压百分比
    double hvTapMax_pct = 5.0;        // 分接上限（±2×2.5% → +5%）
    double hvTapMin_pct = -5.0;       // 分接下限
    bool hvDeltaConnected = true;     // 高压 D 接（false 为 Y 接）
    bool lvStarConnected = true;      // 低压 yn 接（false 为 d 接）

    // ---- 铁芯选型；旧方案缺字段时沿用原椭圆/T形轭计算链 ----
    StructureConfig::CoreShape coreShape = StructureConfig::Ellipse;
    StructureConfig::YokeShape yokeShape = StructureConfig::TYoke;
    QString coreSelectionError() const {
        if (coreShape < StructureConfig::Circle || coreShape > StructureConfig::EllipseLike)
            return QStringLiteral("心柱选型无效，请明确选择有效形状；不能回退为椭圆形计算。");
        if (yokeShape != StructureConfig::SameAsCore && yokeShape != StructureConfig::TYoke)
            return QStringLiteral("铁轭选型无效，请明确选择有效类型；不能回退为T形轭计算。");
        if (coreShape != StructureConfig::Ellipse)
            return QStringLiteral("%1心柱尚未接入整机算法，不能按椭圆形计算或确认。")
                .arg(StructureConfig::coreShapeName(coreShape));
        if (yokeShape != StructureConfig::TYoke)
            return QStringLiteral("同心柱铁轭尚未接入独立算法，不能按T形轭计算或确认。");
        return {};
    }
    // ---- 铁芯几何（当前完整计算仅支持椭圆形）----
    double coreDiameter_mm = 170.0;   // H12 直径（长轴方向直线段的直径）
    double coreStraight_mm = 103.0;   // K12 直线长
    double ellipseAngle_deg = 18.0;   // M12 椭圆角
    double stackFactor = 0.95;        // L16 叠片系数
    double steelThickness_mm = 0.18;  // 硅钢片厚（由牌号前缀决定）
    QString steelGrade = QStringLiteral("B18R065");  // 硅钢牌号
    bool useBaowuSteel = false;       // 宝武首，其他情况使用民营或原有材料口径
    bool useCustomSteelPrice = false; // 选中时覆盖牌号的默认单价，仅影响成本
    double steelPricePerKg = 17.0;
    QString steelPriceGrade; // 候选的价格绑定牌号，不能用于后来换成的其他牌号
    MaterialPrices materialPrices; // 铜、铝、油、油箱基价；与硅钢定价独立
    QString steelPriceError() const {
        if (!useCustomSteelPrice) return {};
        if (!std::isfinite(steelPricePerKg) || steelPricePerKg <= 0.0 || steelPricePerKg > 99999.0)
            return QStringLiteral("自定义硅钢价须为大于0、不超过99999元/kg的有效数值，不允许缺价回退为17元/kg。");
        if (steelPriceGrade.trimmed().isEmpty()
                || canonicalSteelGrade(steelPriceGrade) != canonicalSteelGrade(steelGrade))
            return QStringLiteral("自定义硅钢价绑定牌号%1，与当前牌号%2不一致。请回循环参数设置该牌号价格并重新寻优，不沿用其他牌号价格。")
                .arg(steelPriceGrade, steelGrade);
        return {};
    }
    int seamCount = 5;                // 接缝数
    // Unified default formula constants; legacy per-sheet overrides are never restored.
    // Formula offsets added to current lookup row: G17..S17, F19..I19.
    // Slots 16..20 have no geometry; these values are not editable scheme inputs.
    static constexpr double coreWidthOffsets_mm[20] = {0,5,15,25,45,60,90,130,120,110,100,90,80,60,0,0,0,0,0,0};
    QString coreWidthOffsetError() const { return {}; }
    // Sheet1 L5..L20: add these integer corrections after the geometric sheet-count rounding.
    // Default formula keeps its original +2/-1 supplemental-piece rules.
    // Current geometry has 16 levels; remaining fixed entries are zero.
    static constexpr double coreSheetCountAdjust[20] = {0,0,0,0,0,0,0,0,0,0,0,2,-1,0,0,0};
    QString coreSheetCountAdjustmentError() const { return {}; }
    double coreLossCraftCoef = 1.23;  // 心柱工艺系数（Sheet1 T25），保留旧字段名
    static constexpr double designAreaMode = 0.0; // 统一默认几何叠厚，不提供来源切换
    QString designAreaInputError() const { return {}; }
    static constexpr double unitIronLossMode = 0.0; // 统一按牌号与实际磁密查曲线
    static constexpr double manualCoreLossPerKg_W = 0.0;
    static constexpr double manualYokeLossPerKg_W = 0.0;
    QString coreUnitLossInputError() const { return {}; }
    double yokeLossCraftCoef = 1.23;  // 铁轭工艺系数（Sheet1 W25）
    // 原单H16/M16历史记录，仅供人工对照，不替代查表铁损或现用工艺系数。
    QString legacyUnitLossRecordText;
    QString legacyCraftCoefRecordText;
    // 宽90支持F20自动几何；手填值独立保留，宽80/60仍是工艺手动值。
    bool yokePiece1Auto = true;
    double yokePiece1Stack_mm = 4.0;  // 宽 90 片叠厚（Sheet1 D16）
    double yokePiece2Stack_mm = 1.5;  // 宽 80 片叠厚（Sheet1 D17 手输）
    double yokePiece3Stack_mm = 2.0;  // 宽 60 片叠厚（Sheet1 D18 手输）
    // 轭片宽工艺放大（Sheet1 C6..C8 手输 180：小于该宽度的前若干级片宽抬高）
    double yokeWidenTo_mm = 180.0;    // 抬到的片宽（0=不放大）
    int yokeWidenStages = 3;          // 抬高的级数（C6..C8 共 3 级）
    // 轭阶梯工艺值（Sheet1 E 列 16 级，轭各级外伸半宽；-1 表示按 (C5-Ci)/2 计算）
    double yokeSteps_mm[20] = {0, -1, -1, -1, 0, 0, 5, 10, 15, 25, 35, -1, -1, -1, 0, 0}; // 17..20备用

    // ---- 高压绕组 ----
    double hvBareWidth_mm = 2.05;     // X13 裸线宽（扁线）
    double hvBareThick_mm = 5.52;     // Z13 裸线厚
    int hvParallelCount = 1;          // AB13 并绕
    int hvStackCount = 1;             // AB14 叠绕
    // 保持计算单及旧方案的宽=厚圆线判定；规格由数据库在计算入口校验。
    bool isRoundHighVoltageWire() const { return hvBareWidth_mm == hvBareThick_mm; }
    QString highVoltageWireError() const
    {
        if (!std::isfinite(hvBareWidth_mm) || !std::isfinite(hvBareThick_mm) ||
            hvBareWidth_mm <= 0.0 || hvBareThick_mm <= 0.0)
            return QStringLiteral("高压裸线宽、厚必须是大于零的有效数值");
        if (hvParallelCount <= 0 || hvStackCount <= 0)
            return QStringLiteral("高压并绕、叠绕根数必须是大于零的整数");
        if (isRoundHighVoltageWire()) return QString(); // 圆线不使用扁线绝缘增厚输入
        if (!std::isfinite(hvWireInsulAdd_mm) || hvWireInsulAdd_mm < 0.0)
            return QStringLiteral("高压导线绝缘增厚必须是大于等于零的有效数值");
        return QString();
    }
    int hvTurnsPerLayer = 15;         // W12 高压总层数；保留旧字段名以兼容方案文件
    double hvLayerInsul_mm = 0.0967;  // X35 层间绝缘厚
    double hvWireInsulAdd_mm = 0.15;  // X14/Z14 的总尺寸增厚（不是单边厚度）
    QString hvWireInsulation = QStringLiteral("QZB-2/130"); // U14；Custom保留手填值
    static double insulationIncrement(const QString &type)
    {
        if (type == QLatin1String("QZB-2/130")) return 0.15;
        if (type == QLatin1String("ZB-0.3") || type == QLatin1String("ZLB-0.3")) return 0.35;
        if (type == QLatin1String("ZB-0.45") || type == QLatin1String("ZLB-0.45")) return 0.50;
        return -1.0;
    }
    // 数值仍是计算引擎的唯一来源；旧代码/导入数据有不一致时不能丢弃手填值。
    QString resolvedInsulationType() const
    {
        if (isRoundHighVoltageWire()) return QStringLiteral("RoundTable");
        const double preset = insulationIncrement(hvWireInsulation);
        return preset >= 0.0 && std::abs(preset - hvWireInsulAdd_mm) < 1e-9
            ? hvWireInsulation : QStringLiteral("Custom");
    }
    bool hvCopperWire = true;         // 高压铜导线（false 铝导线）
    int hvCoilFormIdx = 1;            // AC9：1=圆筒式，2=分段圆筒式（两段串联）；2仍禁算
    // 高压轴向油道（宽侧 X30..X34 / 高侧 Y30..Y34，0=无）
    double hvDuctWidthSide[5] = {4, 4, 4, 4, 4};
    double hvDuctHeightSide[5] = {4, 4, 4, 4, 4};

    // ---- 低压绕组（铜箔或铝箔）----
    int lvTurns = 18;                 // AH8 低压匝数
    double lvFoilThick_mm = 1.35;     // AF14 箔厚
    double lvFoilWidth_mm = 323.0;    // AJ14 箔宽
    int lvLayerInsulCount = 1;        // AG26 层间绝缘层数
    double lvLayerInsul_mm = 0.18;    // AI26 层间绝缘厚
    double lvEndInsul_mm = 17.5;      // AI25 端绝缘
    // 原单AG12/AJ12可选工艺记录；保留未录入/未完成文本，不是电磁设计变量。
    QString lvConnectionBarThicknessText = QStringLiteral("6");  // 原计算单 AG12，可修改
    QString lvConnectionBarWidthText = QStringLiteral("50");     // 原计算单 AJ12，可修改
    bool lvCopperFoil = true;         // 低压铜箔（false 铝箔）
    // 低压轴向油道（宽侧 AG28..AG32 / 高侧 AH28..AH32，0=无）
    double lvDuctWidthSide[5] = {3.5, 3.5, 3.5, 3.5, 3.5};
    double lvDuctHeightSide[5] = {3.5, 3.5, 3.5, 3.5, 3.5};

    QString oilDuctInputError() const
    {
        for (int side = 0; side < 2; ++side) {
            const double *widths = side == 0 ? hvDuctWidthSide : lvDuctWidthSide;
            const double *heights = side == 0 ? hvDuctHeightSide : lvDuctHeightSide;
            const QString winding = side == 0 ? QStringLiteral("高压") : QStringLiteral("低压");
            for (int i = 0; i < 5; ++i) {
                if (!std::isfinite(widths[i]) || widths[i] < 0.0)
                    return QStringLiteral("%1油道宽 %2（相间侧）必须是大于等于零的有效数值，0表示该侧停用").arg(winding).arg(i + 1);
                if (!std::isfinite(heights[i]) || heights[i] < 0.0)
                    return QStringLiteral("%1油道高 %2（端部侧）必须是大于等于零的有效数值，0表示该侧停用").arg(winding).arg(i + 1);
            }
        }
        return QString();
    }

    // 分段式完整计算暂限已对照的五组油道均启用；圆筒式原行为不变。
    QString segmentedCoilScopeError() const
    {
        if (hvCoilFormIdx != 2) return {};
        const QString ductError = oilDuctInputError();
        if (!ductError.isEmpty()) return ductError;
        for (int i = 0; i < 5; ++i) {
            if (hvDuctWidthSide[i] <= 0 || hvDuctHeightSide[i] <= 0
                || lvDuctWidthSide[i] <= 0 || lvDuctHeightSide[i] <= 0)
                return QStringLiteral("分段式完整计算目前仅支持高低压五组油道两侧均启用；停用油道的计算依据待核对。");
        }
        return {};
    }

    // 原表独立判定两侧的0值；这些布局只提示，不擅自配对、重排或禁算。
    QString oilDuctLayoutNote() const
    {
        QString note;
        for (int side = 0; side < 2; ++side) {
            const double *widths = side == 0 ? hvDuctWidthSide : lvDuctWidthSide;
            const double *heights = side == 0 ? hvDuctHeightSide : lvDuctHeightSide;
            const QString winding = side == 0 ? QStringLiteral("高压") : QStringLiteral("低压");
            bool stopped = false;
            for (int i = 0; i < 5; ++i) {
                if ((widths[i] > 0.0) != (heights[i] > 0.0))
                    note += QStringLiteral("%1油道%2仅单侧启用；").arg(winding).arg(i + 1);
                if (heights[i] == 0.0) stopped = true;
                else if (stopped)
                    note += QStringLiteral("%1端部油道%2在停用油道之后仍启用；").arg(winding).arg(i + 1);
            }
        }
        return note.isEmpty() ? QString() : note + QStringLiteral("分段与散热需人工核对，程序未自动重排或禁算");
    }

    // ---- 主空道 ----
    double mainDuctWidth_mm = 3.5;    // AD43 高低压间油道
    double mainDuctInsul_mm = 1.0;    // AF43 纸板厚

    // ---- 损耗系数 ----
    double strayLossFactor = 0.11;    // J10 杂散损耗系数
    double leadLoss_W = 0.0;          // 引线损耗记录值，未参与计算；原表J10是杂散系数，非此字段
    double lvExtraLoss_W = 0.0;       // AS45 低压附加损耗

    // ---- 油箱（波纹油箱）----
    double tankBottomOil_mm = 19.0;   // J23 箱底油空
    double tankSideClear_mm = 88.0;   // F24 器身侧净空
    double tankEndClear_mm = 62.0;    // H25 器身端净空
    double tankFoot_mm = 323.0;       // J26 垫脚高
    int waveDepth_mm = 150;           // S45 波纹深
    int waveHeight_mm = 900;          // S46 波纹高
    int wavePitch_mm = 41;            // S47 波纹节距
    double tankRimTrim_mm = 0.0;      // Q22 箱沿高相对默认 75 mm 的方案微调
    double impedanceKxTrim = 0.0;     // Q32 Kx 相对默认公式的方案微调
    std::optional<double> tankRimOverride_mm;
    std::optional<double> impedanceKxOverride;
    static constexpr int coreLaminationStages = 15;
    using LaminationValues = std::array<std::optional<double>, coreLaminationStages>;
    LaminationValues coreHalfStackOverrides_mm{};
    double tankWallTrim_mm = 0.0;     // C14 默认厚度上的本方案微调
    double tankBottomTrim_mm = 0.0;   // C15 默认厚度上的本方案微调
    double phaseClearanceTrim_mm = 0.0; // B48 相间净距微调，由中心距 B49 应用
    double conservatorWeight_kg = 0.0; // 原表D18手工重量；不是储油柜自动选型模型
    static constexpr double waveLongCountAdjust = 0.0; // 不另加波纹片数修正
    QString tankProcessInputError() const {
        return (!std::isfinite(conservatorWeight_kg)||conservatorWeight_kg<0)
            ? QStringLiteral("储油柜重量必须为非负有限数值。") : QString();
    }

    // ---- 其他结构常数 ----
    double phaseGapBase_mm = 3.0;     // B28 相间距基础
    static constexpr double centerDistanceAllowance_mm = 5.0; // 默认中心距进位后固定附加5mm
    bool useEnterpriseLayerInsulationLimit = false;
    double layerInsulationFieldLimit_V_per_mm() const
    {
        return useEnterpriseLayerInsulationLimit ? 5300.0 : 4900.0;
    }
    WindingTrims windingTrims; // 方案级分接匝数及油道分配微调
    static constexpr double activePartHvWeightMode = 0.0; // 默认器身重使用绝缘导线重Z21
    static constexpr double hvAxialAllowance_mm = 1.0; // AA28轴向高度按5mm取整后附加量
    static constexpr double hvDuctLayerRule = 0.0; // 固定默认五档油道层序公式
    static constexpr double impedanceOutputMode = 0.0; // 固定直接输出合成阻抗Q35
    static constexpr double impedanceCalibrationFactor = 1.0;
    QString electricalProcessInputError() const { return {}; }
    QString coreWeightProcessInputError() const { return {}; }
    static constexpr double thermalFormulaMode = 0.0; // 固定默认五档散热公式
    static constexpr double lvThermalExtraMode = 0.0; // 固定默认lvExtraLoss_W热附加链
    QString thermalProcessInputError() const { return {}; }
    static constexpr double oilTopCorrection_K = 6.0; // L51 油顶层温升修正项，旧方案默认为6
    double refFluxDens_T = 1.7;       // AM8 低压参考磁密
};

#endif  // CALCINPUT_H
