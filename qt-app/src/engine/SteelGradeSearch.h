#ifndef STEELGRADESEARCH_H
#define STEELGRADESEARCH_H

#include "IOptimizer.h"
#include "DesignDatabase.h"
#include <QSet>

// 联合寻优仅接受企业表中的牌号，并核对计算数据是否齐全。
inline QString steelGradeSearchError(const DesignDatabase &db, const QString &name, QString *canonical = nullptr)
{
    const QString requested = CalcInput::canonicalSteelGrade(name);
    if (!db.steelGradeChoices().contains(requested))
        return QStringLiteral("牌号%1未收录，请从企业表的11个牌号中重新选择。").arg(requested);
    if (!db.steelGradeExists(requested))
        return QStringLiteral("牌号%1的工艺系数、单价或励磁容量数据待补，暂不能用于联合寻优。").arg(requested);
    if (canonical) *canonical = requested;
    return {};
}

// GUI线程准备。失败时清空快照并保留原因，不能静默删去失效的用户选择。
inline void prepareSteelGradeSearch(OptimizationSettings &settings)
{
    settings.steelGrades.clear();
    settings.steelGradeSelectionError.clear();
    if (!settings.searchSteelGrade) return;
    auto &db = DesignDatabase::instance();
    if (!db.isLoaded() && !db.load()) {
        settings.steelGradeSelectionError = QStringLiteral("硅钢曲线加载失败：") + db.lastError();
        return;
    }
    if (settings.selectedSteelGrades.isEmpty()) {
        settings.steelGradeSelectionError = QStringLiteral("请显式勾选至少一个候选牌号，不会自动补入当前牌号。");
        return;
    }
    QSet<QString> seen;
    for (const auto &name : settings.selectedSteelGrades) {
        QString canonical;
        QString error = steelGradeSearchError(db, name, &canonical);
        if (error.isEmpty() && seen.contains(canonical.toUpper()))
            error = QStringLiteral("候选牌号%1重复，请重新选择。").arg(canonical);
        if (!error.isEmpty()) {
            settings.steelGrades.clear();
            settings.steelGradeSelectionError = error;
            return;
        }
        seen.insert(canonical.toUpper());
        settings.steelGrades.append(canonical);
    }
}

#endif
