#include "EnterCalcPage.h"
#include "PrintOutputData.h"
#include "RibbonBar.h"
#include "RibbonGroup.h"
#include "RibbonButton.h"
#include "SidebarPanel.h"
#include "SchemeTableWidget.h"
#include "PrintTableWidget.h"
#include "EmResultPanel.h"
#include "GridOptimizer.h"
#include "RoundWireSearch.h"
#include "SteelGradeSearch.h"
#include "SchemeConstraints.h"
#include "SchemeStore.h"
#include "RecommendSchemes.h"
#include "SchemePickDialog.h"
#include "SelfLearnDialog.h"
#include "CandidateComparisonDialog.h"
#include "SelfLearningDataset.h"
#include <QFileInfo>
#include "AiAnalysisDialog.h"
#include "QuoteCalculator.h"
#include "CostBasisNotes.h"
#include "ParamTableWidget.h"
#include "SchemeCalculationSheet.h"
#include "CalculationApplicability.h"
#include "../SearchCoverageSettings.h"
#include <QDateTime>
#include <QDir>
#include <algorithm>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QComboBox>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QSizePolicy>
#include <QToolButton>
#include <QSplitter>
#include <QMessageBox>
#include <QFileDialog>
#include <QFile>
#include <QSaveFile>
#include <QTextStream>
#include <QInputDialog>
#include <QDoubleSpinBox>
#include <QDialogButtonBox>
#include <QSettings>
#include <QDialog>
#include <QEvent>
#include <QLineEdit>
#include <QMenu>
#include <QPrinter>
#include <QPrinterInfo>
#include <QPageLayout>
#include <QPrintDialog>
#include <QPrintPreviewDialog>
#include <QPainter>
#include <QFormLayout>
#include <QPlainTextEdit>
#include <QScreen>
#include <QTimer>
#include <QScopedValueRollback>
#include <QListWidget>
#include <memory>

namespace {
class CalculationSheetDialog final : public QDialog
{
public:
    explicit CalculationSheetDialog(QWidget *parent)
        : QDialog(parent), m_owner(parent ? parent->window() : nullptr)
    {
        if (m_owner) m_owner->installEventFilter(this);
    }

protected:
    void changeEvent(QEvent *event) override
    {
        QDialog::changeEvent(event);
        if (event->type() != QEvent::WindowStateChange || !m_owner || !isMinimized()) return;

        const auto oldState = static_cast<QWindowStateChangeEvent *>(event)->oldState();
        if (oldState.testFlag(Qt::WindowMinimized)) return;
        m_restoreState = oldState & (Qt::WindowMaximized | Qt::WindowFullScreen);
        m_minimizedWithOwner = true;

        // Wait for the dialog's native minimize operation before changing the owner.
        QTimer::singleShot(0, this, [this] {
            if (!isVisible() || !isMinimized()) {
                m_minimizedWithOwner = false;
                return;
            }
            if (!m_owner->isMinimized()) m_owner->showMinimized();
        });
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_owner && event->type() == QEvent::WindowStateChange
            && m_minimizedWithOwner && !m_owner->isMinimized()
            && static_cast<QWindowStateChangeEvent *>(event)->oldState().testFlag(Qt::WindowMinimized)) {
            QTimer::singleShot(0, this, [this] {
                if (!m_minimizedWithOwner || m_owner->isMinimized() || !isVisible()) return;
                m_minimizedWithOwner = false;
                setWindowState(m_restoreState);
                raise();
                activateWindow();
            });
        }
        return QDialog::eventFilter(watched, event);
    }

private:
    QWidget *const m_owner;
    Qt::WindowStates m_restoreState;
    bool m_minimizedWithOwner = false;
};
} // namespace

EnterCalcPage::EnterCalcPage(QWidget *parent)
    : QWidget(parent)
{
    m_optSettings = loadOptimizeSettings();   // 循环参数（QSettings 持久化）

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // Title bar with back button
    auto *titleWidget = new QWidget(this);
    titleWidget->setFixedHeight(28);
    titleWidget->setObjectName("PageTitleBar");
    auto *titleLayout = new QHBoxLayout(titleWidget);
    titleLayout->setContentsMargins(4, 0, 4, 0);
    titleLayout->setSpacing(8);

    auto *backBtn = new QPushButton(QStringLiteral("< 返回"), titleWidget);
    backBtn->setFlat(true);
    backBtn->setCursor(Qt::PointingHandCursor);
    backBtn->setStyleSheet("QPushButton { color: #FFFFFF; background: transparent; font-size: 11px; border: none; padding: 2px 8px; }"
                           "QPushButton:hover { background: rgba(255,255,255,0.15); border-radius: 3px; color: #FFFFFF; }");
    connect(backBtn, &QPushButton::clicked, this, &EnterCalcPage::navigateBack);
    titleLayout->addWidget(backBtn);

    auto *titleLabel = new QLabel(
        QStringLiteral("中天伯乐达变压器电磁计算AI寻优软件 V2.0"), titleWidget);
    titleLabel->setAlignment(Qt::AlignCenter);
    titleLabel->setStyleSheet("color: #FFFFFF; background: transparent; font-size: 12px;");
    titleLayout->addWidget(titleLabel, 1);

    mainLayout->addWidget(titleWidget);

    // Tab bar（位于 Ribbon 上方）
    m_tabBar = new QTabBar(this);
    m_tabBar->addTab(QStringLiteral("优化计算"));
    m_tabBar->addTab(QStringLiteral("方案选择"));
    m_tabBar->addTab(QStringLiteral("输出打印"));
    m_tabBar->setExpanding(false);
    m_tabBar->setDrawBase(false);
    m_tabBar->setFixedHeight(30);
    m_tabBar->setStyleSheet(
        "QTabBar { background: #FFFFFF; border-bottom: 1px solid #D3DDD6; }"
        "QTabBar::pane { border: none; }"
        "QTabBar::tab { background: #EDF3EF; color: #607368; border: 1px solid #D3DDD6;"
        "border-bottom: none; padding: 6px 18px; margin-right: 2px; font-size: 12px; }"
        "QTabBar::tab:selected { background: #FFFFFF; color: #185C37;"
        "border-color: #217346; border-bottom: 2px solid #217346; }"
        "QTabBar::tab:hover:!selected { background: #D3DDD6; color: #24362B; }");
    mainLayout->addWidget(m_tabBar);

    // Ribbon stack (shows different ribbon per tab)
    m_ribbonStack = new QWidget(this);
    auto *ribbonStackLayout = new QVBoxLayout(m_ribbonStack);
    ribbonStackLayout->setContentsMargins(0, 0, 0, 0);
    m_optimizeRibbon = new RibbonBar(m_ribbonStack);
    m_schemeRibbon = new RibbonBar(m_ribbonStack);
    m_printRibbon = new RibbonBar(m_ribbonStack);
    buildOptimizeRibbon();
    buildSchemeRibbon();
    buildPrintRibbon();
    ribbonStackLayout->addWidget(m_optimizeRibbon);
    ribbonStackLayout->addWidget(m_schemeRibbon);
    ribbonStackLayout->addWidget(m_printRibbon);
    m_schemeRibbon->hide();
    m_printRibbon->hide();
    mainLayout->addWidget(m_ribbonStack);

    // Stacked content
    m_stack = new QStackedWidget(this);
    setupOptimizeTab();
    setupSchemeTab();
    setupPrintTab();
    connect(m_tabBar, &QTabBar::currentChanged, this, &EnterCalcPage::onTabChanged);
    mainLayout->addWidget(m_stack, 1);

    // Status bar
    m_statusBar = new QLabel(QStringLiteral("就绪"), this);
    m_statusBar->setFixedHeight(22);
    m_statusBar->setStyleSheet("background: #FFFFFF; padding-left: 8px; font-size: 11px;"
                               "color: #607368; border-top: 1px solid #D3DDD6;");
    mainLayout->addWidget(m_statusBar);

    // 网格寻优器（后台线程执行，候选方案与进度经信号回主线程）
    m_optimizer = new GridOptimizer(this);
    connect(m_optimizer, &IOptimizer::progressUpdated,
            this, &EnterCalcPage::onOptimizeProgress);
    connect(m_optimizer, &IOptimizer::stageChanged, this, [this](int stage, int planned) {
        if (m_discardOptimizationResults) return;
        m_optStage = stage;
        m_optStagePlanned = planned;
        onOptimizeProgress(m_runningOptSettings.enhancedCoverage ? m_optProgressPercent : 0);
    });
    connect(m_optimizer, &IOptimizer::candidateReady,
            this, &EnterCalcPage::onOptimizeCandidate);
    connect(m_optimizer, &IOptimizer::candidatesReady,
            this, &EnterCalcPage::onOptimizeCandidates);
    connect(m_optimizer, &IOptimizer::finished,
            this, &EnterCalcPage::onOptimizeFinished);
}

void EnterCalcPage::buildOptimizeRibbon()
{
    auto *g0 = m_optimizeRibbon->addGroup(QString());
    auto *quickBtn = new RibbonButton(QStringLiteral("快速计算"), ":/icons/fast_calc.svg", g0);
    quickBtn->setCheckable(false);
    connect(quickBtn, &QToolButton::clicked, this, &EnterCalcPage::onRunEmCalc);
    g0->addButton(quickBtn);
    auto *verifyBtn = new RibbonButton(QStringLiteral("对拍自检"), ":/icons/verify.svg", g0);
    verifyBtn->setCheckable(false);
    connect(verifyBtn, &QToolButton::clicked, this, &EnterCalcPage::onSelfTest);
    g0->addButton(verifyBtn);
    // AI 解读：当前计算结果 → LLM 解读文字（阶段三）
    auto *aiBtn = new RibbonButton(QStringLiteral("AI 解读"), ":/icons/memory_on.svg", g0);
    aiBtn->setCheckable(false);
    connect(aiBtn, &QToolButton::clicked, this, [this]() {
        if (!m_hasResult) {
            QMessageBox::information(this, QStringLiteral("暂无结果"),
                QStringLiteral("请先执行快速计算或寻优计算，再使用 AI 解读"));
            return;
        }
        const TransformerParams resultParams = currentResultParams();
        const QString data = QStringLiteral(
            "变压器电磁计算结果（引擎输出）：\n"
            "容量: %1 kVA；高压/低压: %2/%3 kV\n"
            "空载损耗: %4 W；负载损耗: %5 W；阻抗电压: %6%\n"
            "心柱磁密: %7 T；铁轭磁密: %8 T\n"
            "空载电流: %9%\n"
            "硅钢片总重: %10 kg；导线总重: %11 kg\n"
            "油面温升: %12 K；高压绕组温升: %13 K；低压绕组温升: %14 K\n"
            "高压电密: %15 A/mm²；低压电密: %16 A/mm²\n"
            "变压器总重: %17 kg；本方案材料合计: %18 元\n"
            "性能标准：空载损耗标准 %19 W，负载损耗标准 %20 W，"
            "阻抗电压标准 %21%，空载电流标准 %22%\n"
            "约束校验：%23")
            .arg(resultParams.capacity_kVA).arg(resultParams.hvRatedVoltage_kV).arg(resultParams.lvRatedVoltage_kV)
            .arg(m_emResult.core.noLoadLoss_W, 0, 'f', 0)
            .arg(m_emResult.winding.loadLoss_W, 0, 'f', 0)
            .arg(m_emResult.impedance.impedance_pct, 0, 'f', 2)
            .arg(m_emResult.core.fluxDensity_core_T, 0, 'f', 3)
            .arg(m_emResult.core.fluxDensity_yoke_T, 0, 'f', 3)
            .arg(m_emResult.core.noLoadCurrent_pct, 0, 'f', 2)
            .arg(m_emResult.core.coreWeight_kg, 0, 'f', 0)
            .arg(m_emResult.winding.wireWeightTotal_kg, 0, 'f', 0)
            .arg(m_emResult.thermal.oilRise_K, 0, 'f', 1)
            .arg(m_emResult.thermal.hvWindingRise_K, 0, 'f', 1)
            .arg(m_emResult.thermal.lvWindingRise_K, 0, 'f', 1)
            .arg(m_emResult.winding.hvCurrentDensity, 0, 'f', 2)
            .arg(m_emResult.winding.lvCurrentDensity, 0, 'f', 2)
            .arg(m_emResult.mass.totalWeight_kg, 0, 'f', 0)
            .arg(m_emResult.cost.materialCost, 0, 'f', 0)
            .arg(resultParams.noLoadLossStd_W, 0, 'f', 0)
            .arg(resultParams.loadLossStd_W, 0, 'f', 0)
            .arg(resultParams.impedanceVoltageStd_pct, 0, 'f', 2)
            .arg(resultParams.noLoadCurrentStd_pct, 0, 'f', 2)
            .arg([&]() {
                const auto check = checkSchemeConstraints(resultParams, m_emResult);
                QString text = check.passed ? QStringLiteral("已启用指标通过")
                                            : check.violations.join(QStringLiteral("；"));
                if (!check.skippedChecks.isEmpty())
                    text += QStringLiteral("；未校核：") + check.skippedChecks.join(QStringLiteral("、"));
                return text;
            }());
        AiAnalysisDialog dlg(QStringLiteral("AI 计算结果解读"),
            QStringLiteral("任务：解读该电磁计算结果，评估各项指标是否达标、"
                           "哪些指标偏离标准较大，并给出调整设计变量的方向建议。"),
            data, this);
        dlg.exec();
    });
    g0->addButton(aiBtn);
    m_optimizeRibbon->addSeparator();

    // 循环参数（可编辑）：寻优网格范围/步长配置，独立成组（在初始化设置之前）
    auto *gLoop = m_optimizeRibbon->addGroup(QStringLiteral("循环参数"));
    auto *loopBtn = new RibbonButton(QStringLiteral("循环参数设置"), ":/icons/loop_param.svg", gLoop);
    loopBtn->setCheckable(false);
    connect(loopBtn, &QToolButton::clicked, this, [this]() {
        if (m_optRunning) {
            QMessageBox::information(this, QStringLiteral("寻优进行中"),
                QStringLiteral("本轮订单与搜索设置已冻结。请在寻优结束后修改循环参数。"));
            return;
        }
        if (const auto settings = showLoopParamsDialog()) {
            m_optSettings = *settings;
            m_statusBar->setText(QStringLiteral(
                "循环参数已更新：首轮%1组合，总处理预算%2组合，点击「开始运行计算」生效")
                .arg(settings->plannedCount()).arg(settings->combinationBudget));
        }
    });
    gLoop->addButton(loopBtn);
    auto *statsBtn = new RibbonButton(QStringLiteral("寻优统计"), ":/icons/init_info.svg", gLoop);
    statsBtn->setCheckable(false);
    connect(statsBtn, &QToolButton::clicked, this, &EnterCalcPage::showOptimizationSummary);
    gLoop->addButton(statsBtn);
    m_optimizeRibbon->addSeparator();

    auto *g1 = m_optimizeRibbon->addGroup(QStringLiteral("初始化设置(从左到右顺序查看)"));
    // 只读查看入口：展示各项配置当前值（编辑入口在参数设置页，寻优前可在此核对）
    const QStringList initButtons = {
        QStringLiteral("产品结构"), QStringLiteral("材料选择"),
        QStringLiteral("修正参数"),
        QStringLiteral("约束条件"), QStringLiteral("初始化信息")
    };
    for (int i = 0; i < initButtons.size(); ++i) {
        auto *btn = new RibbonButton(initButtons[i],
            QStringLiteral(":/icons/%1.svg").arg(
                QStringList{"product", "material", "adjust",
                            "constraint", "init_info"}[i]), g1);
        btn->setCheckable(false);
        // 循环参数按钮已移出（独立成组）：查看索引 0/1/2 顺延，4/5 前移一位
        const int viewIndex = (i <= 2) ? i : i + 1;
        connect(btn, &QToolButton::clicked, this,
                [this, viewIndex]() { showInitInfoDialog(viewIndex); });
        g1->addButton(btn);
    }
    m_optimizeRibbon->addSeparator();

    auto *gMem = m_optimizeRibbon->addGroup(QStringLiteral("学习记忆"));
    auto *memBtn = new RibbonButton(QStringLiteral("打开记忆功能"), ":/icons/memory_on.svg", gMem);
    memBtn->setCheckable(false);
    // 从记忆库选择方案：应用后立即重新计算（与侧边栏方案库选择同链路）
    connect(memBtn, &QToolButton::clicked, this, [this]() {
        QVector<SchemeStore::SchemeEntry> entries =
            SchemeStore::loadEntries(SchemeStore::memorySchemesPath());
        if (entries.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("记忆库为空"),
                QStringLiteral("暂无使用记录，进入计算后将自动记录方案"));
            return;
        }
        SchemePickDialog dlg(QStringLiteral("从记忆库中选择"), entries,
                             SchemeStore::memorySchemesPath(), this);
        if (dlg.exec() == QDialog::Accepted && dlg.hasSelection()) {
            runEmCalcInput(dlg.selectedEntry().input);
        }
    });
    gMem->addButton(memBtn);

    // AI 自学习：保留实测对比，学习样本独立管理；无模型不接管原公式。
    auto *learnBtn = new RibbonButton(QStringLiteral("自学习管理"), ":/icons/ai_assist.svg", gMem);
    learnBtn->setCheckable(false);
    connect(learnBtn, &QToolButton::clicked, this, [this]() {
        SelfLearnDialog dlg(this);
        dlg.exec();
    });
    gMem->addButton(learnBtn);
    m_optimizeRibbon->addSeparator();

    auto *g2 = m_optimizeRibbon->addGroup(QStringLiteral("寻优计算"));
    auto *startBtn = new RibbonButton(QStringLiteral("开始运行计算"), ":/icons/play.svg", g2);
    startBtn->setCheckable(false);
    connect(startBtn, &QToolButton::clicked, this, &EnterCalcPage::onOptimizeStart);
    g2->addButton(startBtn);
    m_pauseBtn = new RibbonButton(QStringLiteral("暂停计算"), ":/icons/pause.svg", g2);
    m_pauseBtn->setCheckable(false);
    connect(m_pauseBtn, &QToolButton::clicked, this, &EnterCalcPage::onOptimizePause);
    g2->addButton(m_pauseBtn);
    auto *stopBtn = new RibbonButton(QStringLiteral("停止计算"), ":/icons/stop.svg", g2);
    stopBtn->setCheckable(false);
    connect(stopBtn, &QToolButton::clicked, this, &EnterCalcPage::onOptimizeStop);
    g2->addButton(stopBtn);
    m_optimizeRibbon->addSeparator();

    auto *g3 = m_optimizeRibbon->addGroup(QStringLiteral("方案库"));
    auto *schemeBtn = new RibbonButton(QStringLiteral("进入方案选择"), ":/icons/scheme.svg", g3);
    schemeBtn->setCheckable(false);
    connect(schemeBtn, &QToolButton::clicked, this, [this]() {
        m_tabBar->setCurrentIndex(1);
    });
    g3->addButton(schemeBtn);
}

// 方案选择 Ribbon：与原型图五组布局一致
// 显示选项 | 排序与筛选 | 合并模式 | 方案库比较 | 方案选择
void EnterCalcPage::buildSchemeRibbon()
{
    const QString chkStyle = QStringLiteral("QCheckBox { color: #24362B; font-size: 11px; spacing: 4px; }");

    // ---- 组1 显示选项：两行（勾选+标签+控件）----
    auto *g1 = m_schemeRibbon->addGroup(QStringLiteral("显示选项"));
    auto *rows = new QWidget(g1);
    auto *rowLayout = new QVBoxLayout(rows);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    rowLayout->setSpacing(4);
    auto *row1 = new QHBoxLayout();
    row1->setSpacing(4);
    m_showMainChk = new QCheckBox(QStringLiteral("显示主要参数"), rows);
    m_showMainChk->setStyleSheet(chkStyle);
    connect(m_showMainChk, &QCheckBox::toggled, this, [this](bool on) {
        // 勾选=仅显示主要参数列，其余隐藏
        const QList<int> mainCols = {1, 2, 4, 6, 7, 8, 9, 10, 11};
        for (int c = 1; c < m_schemeTable->columnCount(); ++c)
            m_schemeTable->setColumnHidden(c, on && !mainCols.contains(c));
        m_statusBar->setText(on ? QStringLiteral("已切换为主要参数显示")
                                : QStringLiteral("已显示全部参数列"));
    });
    row1->addWidget(m_showMainChk);
    row1->addWidget(new QLabel(QStringLiteral("显示数量:"), rows));
    m_showCountSpin = new QSpinBox(rows);
    m_showCountSpin->setRange(1, 5000);
    m_showCountSpin->setValue(500);
    m_showCountSpin->setFixedWidth(70);
    connect(m_showCountSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &EnterCalcPage::onShowCountChanged);
    row1->addWidget(m_showCountSpin);
    rowLayout->addLayout(row1);
    auto *row2 = new QHBoxLayout();
    row2->setSpacing(4);
    m_observeChk = new QCheckBox(QStringLiteral("观察完整参数"), rows);
    m_observeChk->setStyleSheet(chkStyle);
    connect(m_observeChk, &QCheckBox::toggled, this, &EnterCalcPage::onObserveToggled);
    row2->addWidget(m_observeChk);
    row2->addWidget(new QLabel(QStringLiteral("显示方式:"), rows));
    m_showModeCombo = new QComboBox(rows);
    m_showModeCombo->addItems({QStringLiteral("材料合计"), QStringLiteral("铁芯导线"),
                               QStringLiteral("铁芯直径"), QStringLiteral("低压匝数")});
    m_showModeCombo->setToolTip(CostBasisNotes::engine());
    m_showModeCombo->setFixedWidth(90);
    connect(m_showModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &EnterCalcPage::onShowModeChanged);
    row2->addWidget(m_showModeCombo);
    rowLayout->addLayout(row2);
    g1->addWidget(rows);
    m_schemeRibbon->addSeparator();

    // ---- 组2 排序与筛选：左列排序（升/降/取消）+ 右列筛选（筛选/高级/选择/取消）----
    // Ribbon 内容区高约86px，多行堆叠按钮需紧凑化（小图标+文字右置），避免重合
    const auto compact = [](RibbonButton *b) {
        b->setIconSize(QSize(16, 16));
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setMinimumSize(70, 20);
        b->setMaximumHeight(20);
        b->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        // 覆盖主题 4px 内边距，避免小高度下内容被裁切
        b->setStyleSheet("QToolButton { padding: 0px 4px; }");
    };
    auto *g2 = m_schemeRibbon->addGroup(QStringLiteral("排序与筛选"));
    auto *sortCol = new QVBoxLayout();
    sortCol->setSpacing(1);
    auto *ascBtn = new RibbonButton(QStringLiteral("升序"), ":/icons/sort_asc.svg", g2);
    compact(ascBtn);
    ascBtn->setCheckable(false);
    connect(ascBtn, &QToolButton::clicked, this, [this]() { onSortSchemes(true); });
    sortCol->addWidget(ascBtn);
    auto *descBtn = new RibbonButton(QStringLiteral("降序"), ":/icons/sort_desc.svg", g2);
    compact(descBtn);
    descBtn->setCheckable(false);
    connect(descBtn, &QToolButton::clicked, this, [this]() { onSortSchemes(false); });
    sortCol->addWidget(descBtn);
    auto *sortCancelBtn = new RibbonButton(QStringLiteral("取消"), ":/icons/sort_cancel.svg", g2);
    compact(sortCancelBtn);
    sortCancelBtn->setCheckable(false);
    connect(sortCancelBtn, &QToolButton::clicked, this, &EnterCalcPage::onSortCancel);
    sortCol->addWidget(sortCancelBtn);
    g2->contentLayout()->addLayout(sortCol);
    // 筛选单独一列（图标在上、文字在下）
    auto *filterBtn = new RibbonButton(QStringLiteral("筛选"), ":/icons/filter.svg", g2);
    filterBtn->setCheckable(false);
    connect(filterBtn, &QToolButton::clicked, this, &EnterCalcPage::onFilterSchemes);
    g2->addButton(filterBtn);
    // 高级列：高级/选择/取消
    auto *filterCol = new QVBoxLayout();
    filterCol->setSpacing(1);
    auto *advBtn = new RibbonButton(QStringLiteral("高级"), ":/icons/filter_adv.svg", g2);
    compact(advBtn);
    advBtn->setCheckable(false);
    connect(advBtn, &QToolButton::clicked, this, &EnterCalcPage::onFilterAdvanced);
    filterCol->addWidget(advBtn);
    auto *pickBtn = new RibbonButton(QStringLiteral("选择"), ":/icons/filter_pick.svg", g2);
    compact(pickBtn);
    pickBtn->setCheckable(false);
    connect(pickBtn, &QToolButton::clicked, this, &EnterCalcPage::onFilterPick);
    filterCol->addWidget(pickBtn);
    auto *filterCancelBtn = new RibbonButton(QStringLiteral("取消"), ":/icons/filter_clear.svg", g2);
    compact(filterCancelBtn);
    filterCancelBtn->setCheckable(false);
    connect(filterCancelBtn, &QToolButton::clicked, this, &EnterCalcPage::onFilterCancel);
    filterCol->addWidget(filterCancelBtn);
    g2->contentLayout()->addLayout(filterCol);
    // 切换、查找替换各自单独一列（图标在上、文字在下）
    auto *switchBtn = new RibbonButton(QStringLiteral("切换"), ":/icons/switch_az.svg", g2);
    switchBtn->setCheckable(false);
    connect(switchBtn, &QToolButton::clicked, this, &EnterCalcPage::onSwitchSortColumn);
    g2->addButton(switchBtn);
    auto *findBtn = new RibbonButton(QStringLiteral("查找替换"), ":/icons/find_replace.svg", g2);
    findBtn->setCheckable(false);
    connect(findBtn, &QToolButton::clicked, this, &EnterCalcPage::onFindScheme);
    g2->addButton(findBtn);
    m_schemeRibbon->addSeparator();

    // ---- 组3 合并模式 ----
    auto *g3 = m_schemeRibbon->addGroup(QStringLiteral("合并模式"));
    auto *mergeSetBtn = new RibbonButton(QStringLiteral("设置合并模式"), ":/icons/merge_set.svg", g3);
    mergeSetBtn->setCheckable(false);
    connect(mergeSetBtn, &QToolButton::clicked, this, &EnterCalcPage::onMergeSet);
    g3->addButton(mergeSetBtn);
    auto *mergeToggleBtn = new RibbonButton(QStringLiteral("切换合并模式"), ":/icons/merge_toggle.svg", g3);
    mergeToggleBtn->setCheckable(false);
    connect(mergeToggleBtn, &QToolButton::clicked, this, &EnterCalcPage::onMergeToggle);
    g3->addButton(mergeToggleBtn);
    m_schemeRibbon->addSeparator();

    // ---- 组4 方案库比较 ----
    auto *g4 = m_schemeRibbon->addGroup(QStringLiteral("方案库比较"));
    auto *compareBtn = new RibbonButton(QStringLiteral("方案库比较"), ":/icons/compare.svg", g4);
    compareBtn->setCheckable(false);
    connect(compareBtn, &QToolButton::clicked, this, &EnterCalcPage::onCompareLibrary);
    g4->addButton(compareBtn);
    // AI 对比：方案表前若干方案汇总指标 → LLM 对比评价（阶段三）
    auto *aiCompareBtn = new RibbonButton(QStringLiteral("AI 对比"), ":/icons/memory_on.svg", g4);
    aiCompareBtn->setCheckable(false);
    connect(aiCompareBtn, &QToolButton::clicked, this, [this]() {
        // 取方案表前 5 个方案的汇总指标（方案序号 + 引擎输出）
        if (m_schemeData.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("暂无方案"),
                QStringLiteral("请先执行计算或寻优生成方案，再使用 AI 对比"));
            return;
        }
        QList<int> idxs = m_schemeData.keys();
        std::sort(idxs.begin(), idxs.end());
        QString data = QStringLiteral("候选方案对比（均为引擎计算结果）：\n");
        int count = 0;
        for (int idx : idxs) {
            if (count++ >= 5) break;   // 最多 5 个，控制 token
            const auto &c = m_schemeData.value(idx);
            const auto &r = c.result;
            data += QStringLiteral(
                "方案%1：本方案材料合计 %2 元；空载损耗 %3 W；负载损耗 %4 W；"
                "阻抗电压 %5%；心柱磁密 %6 T；油面温升 %7 K；"
                "铁芯直径 %8 mm；低压匝数 %9\n")
                .arg(idx)
                .arg(c.scheme.costCuFeOil, 0, 'f', 0)
                .arg(r.core.noLoadLoss_W, 0, 'f', 0)
                .arg(r.winding.loadLoss_W, 0, 'f', 0)
                .arg(r.impedance.impedance_pct, 0, 'f', 2)
                .arg(r.core.fluxDensity_core_T, 0, 'f', 3)
                .arg(r.thermal.oilRise_K, 0, 'f', 1)
                .arg(c.input.coreDiameter_mm, 0, 'f', 0)
                .arg(c.input.lvTurns);
        }
        AiAnalysisDialog dlg(QStringLiteral("AI 方案对比"),
            QStringLiteral("任务：对比以上候选方案，从成本、损耗性能、温升等维度"
                           "评价各方案优劣，给出推荐排序和理由。"),
            data, this);
        dlg.exec();
    });
    g4->addButton(aiCompareBtn);
    auto *dnnCompareBtn=new RibbonButton(QStringLiteral("DNN旁路对比"),":/icons/compare.svg",g4);
    dnnCompareBtn->setObjectName("openCandidateComparison");dnnCompareBtn->setCheckable(false);
    dnnCompareBtn->setToolTip(QStringLiteral("仅对当前可见候选生成独立修正值，不改变正式方案或排名。"));
    connect(dnnCompareBtn,&QToolButton::clicked,this,&EnterCalcPage::onCandidateComparison);
    g4->addButton(dnnCompareBtn);
    m_schemeRibbon->addSeparator();

    // ---- 组5 方案选择：方案库/方案序号 + 方案确认 ----
    auto *g5 = m_schemeRibbon->addGroup(QStringLiteral("方案选择"));
    auto *selWidget = new QWidget(g5);
    auto *selLayout = new QVBoxLayout(selWidget);
    selLayout->setContentsMargins(0, 0, 0, 0);
    selLayout->setSpacing(6);
    auto *libRow = new QHBoxLayout();
    libRow->setSpacing(4);
    libRow->addWidget(new QLabel(QStringLiteral("选择方案库:"), selWidget));
    m_libIndexSpin = new QSpinBox(selWidget);
    m_libIndexSpin->setRange(1, 99);
    m_libIndexSpin->setValue(1);
    m_libIndexSpin->setFixedWidth(70);
    connect(m_libIndexSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &EnterCalcPage::onLibIndexChanged);
    libRow->addWidget(m_libIndexSpin);
    selLayout->addLayout(libRow);
    auto *schemeRow = new QHBoxLayout();
    schemeRow->setSpacing(4);
    schemeRow->addWidget(new QLabel(QStringLiteral("选择方案:"), selWidget));
    m_schemeIndexSpin = new QSpinBox(selWidget);
    m_schemeIndexSpin->setRange(1, 9999);
    m_schemeIndexSpin->setValue(1);
    m_schemeIndexSpin->setFixedWidth(70);
    connect(m_schemeIndexSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &EnterCalcPage::onSchemeIndexChanged);
    schemeRow->addWidget(m_schemeIndexSpin);
    selLayout->addLayout(schemeRow);
    g5->addWidget(selWidget);

    // ---- 组6 方案存储：批量保存/打开方案库（JSON 文件持久化）----
    auto *g6 = m_schemeRibbon->addGroup(QStringLiteral("方案存储"));
    auto *openLibBtn = new RibbonButton(QStringLiteral("打开方案库"), ":/icons/library.svg", g6);
    openLibBtn->setCheckable(false);
    connect(openLibBtn, &QToolButton::clicked, this, &EnterCalcPage::onLoadSchemes);
    g6->addButton(openLibBtn);
}

// 输出打印 Ribbon：与原型图两组布局一致
// 打印（设置/快速/打印/预览/报价单/计算单/三张参数表）| 输出Excel
void EnterCalcPage::buildPrintRibbon()
{
    auto *g1 = m_printRibbon->addGroup(QStringLiteral("打印"));
    auto *setupBtn = new RibbonButton(QStringLiteral("打印设置"), ":/icons/print_setup.svg", g1);
    setupBtn->setCheckable(false);
    connect(setupBtn, &QToolButton::clicked, this, &EnterCalcPage::onPrintSetup);
    g1->addButton(setupBtn);
    auto *b1 = new RibbonButton(QStringLiteral("快速打印"), ":/icons/print_fast.svg", g1);
    b1->setCheckable(false);
    connect(b1, &QToolButton::clicked, this, &EnterCalcPage::onQuickPrint);
    g1->addButton(b1);
    auto *b2 = new RibbonButton(QStringLiteral("打印"), ":/icons/print.svg", g1);
    b2->setCheckable(false);
    connect(b2, &QToolButton::clicked, this, &EnterCalcPage::onPrint);
    g1->addButton(b2);
    auto *b3 = new RibbonButton(QStringLiteral("打印预览"), ":/icons/preview.svg", g1);
    b3->setCheckable(false);
    connect(b3, &QToolButton::clicked, this, &EnterCalcPage::onPrintPreview);
    g1->addButton(b3);
    auto *quoteBtn = new RibbonButton(QStringLiteral("材料成本明细"), ":/icons/quote_open.svg", g1);
    quoteBtn->setToolTip(CostBasisNotes::engine());
    quoteBtn->setCheckable(false);
    connect(quoteBtn, &QToolButton::clicked, this, &EnterCalcPage::onOpenQuote);
    g1->addButton(quoteBtn);
    auto *sheetBtn = new RibbonButton(QStringLiteral("打开计算单"), ":/icons/calc_sheet.svg", g1);
    sheetBtn->setCheckable(false);
    connect(sheetBtn, &QToolButton::clicked, this, &EnterCalcPage::onOpenCalcSheet);
    g1->addButton(sheetBtn);
    // 三张参数表：紧凑堆叠一列
    const auto compact = [](RibbonButton *b) {
        b->setIconSize(QSize(16, 16));
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setMinimumSize(150, 20);
        b->setMaximumHeight(20);
        b->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        b->setStyleSheet("QToolButton { padding: 0px 4px; }");
    };
    auto *tablesCol = new QVBoxLayout();
    tablesCol->setSpacing(1);
    auto *t1 = new RibbonButton(QStringLiteral("打开绝缘半径表"), ":/icons/table_open.svg", g1);
    compact(t1);
    t1->setCheckable(false);
    connect(t1, &QToolButton::clicked, this, &EnterCalcPage::onOpenInsulRadiusTable);
    tablesCol->addWidget(t1);
    auto *t2 = new RibbonButton(QStringLiteral("打开铁芯尺寸表"), ":/icons/table_open.svg", g1);
    compact(t2);
    t2->setCheckable(false);
    connect(t2, &QToolButton::clicked, this, &EnterCalcPage::onOpenCoreSizeTable);
    tablesCol->addWidget(t2);
    auto *t3 = new RibbonButton(QStringLiteral("打开性能参数比对表"), ":/icons/table_open.svg", g1);
    compact(t3);
    t3->setCheckable(false);
    connect(t3, &QToolButton::clicked, this, &EnterCalcPage::onOpenPerfCompareTable);
    tablesCol->addWidget(t3);
    g1->contentLayout()->addLayout(tablesCol);
    m_printRibbon->addSeparator();

    auto *g2 = m_printRibbon->addGroup(QStringLiteral("输出Excel"));
    auto *docBtn = new RibbonButton(QStringLiteral("导出计算单与成本清单"), ":/icons/excel_export.svg", g2);
    docBtn->setCheckable(false);
    connect(docBtn, &QToolButton::clicked, this, &EnterCalcPage::onExportDocuments);
    g2->addButton(docBtn);
    auto *b4 = new RibbonButton(QStringLiteral("输出外部文件"), ":/icons/excel_export.svg", g2);
    b4->setCheckable(false);
    connect(b4, &QToolButton::clicked, this, &EnterCalcPage::onExportCsv);
    g2->addButton(b4);
    auto *stackBtn = new RibbonButton(QStringLiteral("叠铁铁芯片下料表"), ":/icons/excel_stack.svg", g2);
    stackBtn->setCheckable(false);
    connect(stackBtn, &QToolButton::clicked, this, &EnterCalcPage::onExportStackTable);
    g2->addButton(stackBtn);
    auto *cfgBtn = new RibbonButton(QStringLiteral("计算单配置关联"), ":/icons/excel_star.svg", g2);
    cfgBtn->setCheckable(false);
    connect(cfgBtn, &QToolButton::clicked, this, &EnterCalcPage::onCalcSheetConfig);
    g2->addButton(cfgBtn);
    auto *swBtn = new RibbonButton(QStringLiteral("保存为软件计算单"), ":/icons/excel_save.svg", g2);
    swBtn->setCheckable(false);
    connect(swBtn, &QToolButton::clicked, this, &EnterCalcPage::onSaveSoftwareSheet);
    g2->addButton(swBtn);
    m_printRibbon->addSeparator();
    auto *customBtn = new RibbonButton(QStringLiteral("保存为自定义计算单"), ":/icons/excel_custom.svg", g2);
    customBtn->setCheckable(false);
    connect(customBtn, &QToolButton::clicked, this, &EnterCalcPage::onSaveCustomSheet);
    g2->addButton(customBtn);
    m_printRibbon->addSeparator();

    // ---- AI 说明草稿：基于引擎输出生成计算书文字说明（阶段三）----
    auto *g3 = m_printRibbon->addGroup(QStringLiteral("AI 辅助"));
    auto *aiDraftBtn = new RibbonButton(QStringLiteral("AI 说明草稿"), ":/icons/memory_on.svg", g3);
    aiDraftBtn->setCheckable(false);
    connect(aiDraftBtn, &QToolButton::clicked, this, [this]() {
        if (!m_hasResult) {
            onRunEmCalc();
            if (!m_hasResult) {
                return;
            }
        }
        // 只发送起草说明需要的关键输入与结果，避免把整张计算单全部送入上下文。
        const CalcInput &input = m_lastInput;
        const TransformerParams params = currentResultParams();
        const auto value = [](double number, int precision) {
            return QString::number(number, 'f', precision);
        };
        QString data = QStringLiteral("当前已计算方案摘要（仅供文字说明）：\n");
        data += QStringLiteral("产品型号：%1\n").arg(params.productModel);
        data += QStringLiteral("额定容量：%1 kVA；高压：%2 kV；低压：%3 kV\n")
                    .arg(value(input.capacity_kVA, 0), value(input.hvRated_kV, 2),
                         value(input.lvRated_kV, 1));
        data += QStringLiteral("联结组别：%1；硅钢牌号：%2；铁芯直径：%3 mm；椭圆角：%4°；叠片系数：%5\n")
                    .arg(params.connectionGroup, input.steelGrade,
                         value(input.coreDiameter_mm, 1), value(input.ellipseAngle_deg, 1),
                         value(input.stackFactor, 3));
        data += QStringLiteral("高压绕组：%1导线，裸线尺寸%2 × %3 mm；低压绕组：%4箔，%5匝，箔尺寸%6 × %7 mm\n")
                    .arg(input.hvCopperWire ? QStringLiteral("铜") : QStringLiteral("铝"),
                         value(input.hvBareWidth_mm, 3), value(input.hvBareThick_mm, 3),
                         input.lvCopperFoil ? QStringLiteral("铜") : QStringLiteral("铝"),
                         QString::number(input.lvTurns), value(input.lvFoilThick_mm, 3),
                         value(input.lvFoilWidth_mm, 1));
        data += QStringLiteral("计算结果：心柱截面%1 cm²；磁密%2 T；硅钢片重%3 kg；空载损耗%4 W；负载损耗%5 W；阻抗电压%6%；\n")
                    .arg(value(m_emResult.core.coreArea_cm2, 2),
                         value(m_emResult.core.fluxDensity_core_T, 3),
                         value(m_emResult.core.coreWeight_kg, 0),
                         value(m_emResult.core.noLoadLoss_W, 0),
                         value(m_emResult.winding.loadLoss_W, 0),
                         value(m_emResult.impedance.impedance_pct, 2));
        data += QStringLiteral("温升：油面%1 K；高压绕组%2 K；低压绕组%3 K。总重%4 kg；材料合计%5 元。\n")
                    .arg(value(m_emResult.thermal.oilRise_K, 1),
                         value(m_emResult.thermal.hvWindingRise_K, 1),
                         value(m_emResult.thermal.lvWindingRise_K, 1),
                         value(m_emResult.mass.totalWeight_kg, 0),
                         value(m_emResult.cost.materialCost, 0));
        data += QStringLiteral("未提供明确性能限值的数据，不作达标判定。\n");
        AiAnalysisDialog dlg(QStringLiteral("AI 计算书说明草稿"),
            QStringLiteral("任务：为该变压器计算单起草约200字的中文说明，简要概述产品、主要设计输入和计算结果。"
                           "只引用提供的数据，不得编造或自行推算；没有明确限值时不得宣称性能达标。"),
            data, this, 512, 180);
        dlg.exec();
    });
    g3->addButton(aiDraftBtn);
}

// 初始化设置组只读查看弹窗：6 个按钮分别展示各项配置当前值；
// 数值来自参数设置页（m_params/m_config/m_calcInput）与寻优默认设置
void EnterCalcPage::showInitInfoDialog(int index)
{
    // 生成「键: 值」只读表格弹窗
    const auto makeDialog = [this](const QString &title,
                                   const QVector<QPair<QString, QString>> &rows) {
        auto *dlg = new QDialog(this);
        dlg->setWindowTitle(title);
        dlg->setModal(true);
        dlg->resize(420, 360);
        auto *layout = new QVBoxLayout(dlg);
        layout->setContentsMargins(12, 12, 12, 12);
        auto *table = new QTableWidget(rows.size(), 2, dlg);
        table->setHorizontalHeaderLabels({QStringLiteral("配置项"), QStringLiteral("当前值")});
        table->verticalHeader()->setVisible(false);
        table->horizontalHeader()->setStretchLastSection(true);
        table->setColumnWidth(0, 160);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setAlternatingRowColors(true);
        for (int i = 0; i < rows.size(); ++i) {
            table->setItem(i, 0, new QTableWidgetItem(rows[i].first));
            table->setItem(i, 1, new QTableWidgetItem(rows[i].second));
        }
        layout->addWidget(table, 1);
        auto *closeBtn = new QPushButton(QStringLiteral("关闭"), dlg);
        closeBtn->setCursor(Qt::PointingHandCursor);
        closeBtn->setStyleSheet(
            "QPushButton { background: #217346; color: #F3F5F4; font-size: 12px;"
            " padding: 6px 20px; border: none; border-radius: 4px; font-weight: bold; }"
            "QPushButton:hover { background: #185C37; }");
        connect(closeBtn, &QPushButton::clicked, dlg, &QDialog::accept);
        layout->addWidget(closeBtn, 0, Qt::AlignCenter);
        dlg->exec();
        dlg->deleteLater();
    };

    // 结构配置枚举值转中文标签
    const auto coreTypeStr = [this]() {
        switch (m_config.coreType) {
        case StructureConfig::StackedSilicon:   return QStringLiteral("叠铁芯");
        case StructureConfig::StereoscopicRoll: return QStringLiteral("立体卷铁芯");
        case StructureConfig::PlanarAmorphous:  return QStringLiteral("平面非晶合金");
        }
        return QStringLiteral("未知");
    };
    const auto coreShapeStr = [this]() {
        switch (m_config.coreShape) {
        case StructureConfig::Circle:     return QStringLiteral("圆形");
        case StructureConfig::LongRound:  return QStringLiteral("长圆形");
        case StructureConfig::Ellipse:    return QStringLiteral("椭圆形");
        case StructureConfig::HalfEllipse: return QStringLiteral("半椭圆形");
        case StructureConfig::EllipseLike: return QStringLiteral("类椭圆型");
        }
        return QStringLiteral("未知");
    };
    const auto windingStr = [this]() {
        return m_config.windingForm == StructureConfig::DualSplit
                   ? QStringLiteral("双分裂") : QStringLiteral("双绕组");
    };
    const auto hvCoilStr = [this]() {
        return m_config.hvCoilStructure == StructureConfig::TwoSegCylinder
                   ? QStringLiteral("分段圆筒式（两段串联）") : QStringLiteral("多层圆筒式");
    };

    switch (index) {
    case 0: {  // 产品结构（参数设置页 Ribbon 选型结果）
        makeDialog(QStringLiteral("产品结构 - 当前配置"), {
            { QStringLiteral("变压器大类"),
              m_config.category == StructureConfig::OilImmersed
                  ? QStringLiteral("油浸式") : QStringLiteral("干式") },
            { QStringLiteral("绕组工艺"),
              m_config.windingProcess == StructureConfig::FoilWound
                  ? QStringLiteral("箔绕") : QStringLiteral("线绕") },
            { QStringLiteral("铁芯结构"), coreTypeStr() },
            { QStringLiteral("铁芯截面形状"), coreShapeStr() },
            { QStringLiteral("绕组方式"), windingStr() },
            { QStringLiteral("高压线圈结构"), hvCoilStr() },
            { QStringLiteral("计算模式"),
              m_config.calcMode == StructureConfig::Professional
                  ? QStringLiteral("专业模式") : QStringLiteral("正常模式") },
        });
        break;
    }
    case 1: {  // 材料选择（设计变量中的材料项，单价见系统设置页）
        makeDialog(QStringLiteral("材料选择 - 当前配置"), {
            { QStringLiteral("硅钢片牌号"), m_calcInput.steelGrade },
            { QStringLiteral("硅钢片厚度(mm)"),
              QString::number(m_calcInput.steelThickness_mm) },
            { QStringLiteral("低压线圈材料"), m_calcInput.lvCopperFoil
                  ? QStringLiteral("铜箔") : QStringLiteral("铝箔") },
            { QStringLiteral("高压线圈材料"), m_calcInput.hvCopperWire
                  ? QStringLiteral("铜导线") : QStringLiteral("铝导线") },
            { QStringLiteral("材料单价"),
              QStringLiteral("见系统设置页「报价参数」") },
        });
        break;
    }
    case 2: {  // 修正参数（寻优出发点，参数设置页表格编辑值）
        makeDialog(QStringLiteral("修正参数 - 当前设计变量基准"), {
            { QStringLiteral("铁芯直径(mm)"),
              QString::number(m_calcInput.coreDiameter_mm) },
            { QStringLiteral("直线段长(mm)"),
              QString::number(m_calcInput.coreStraight_mm) },
            { QStringLiteral("低压匝数"), QString::number(m_calcInput.lvTurns) },
            { QStringLiteral("高压总层数 W12"),
              QString::number(m_calcInput.hvTurnsPerLayer) },
            { QStringLiteral("主空道宽(mm)"),
              QString::number(m_calcInput.mainDuctWidth_mm) },
            { QStringLiteral("叠片系数"), QString::number(m_calcInput.stackFactor) },
            { QStringLiteral("修改入口"), QStringLiteral("返回参数设置页编辑") },
        });
        break;
    }
    case 4: {  // 约束条件（性能指标标准值与允许偏差）
        makeDialog(QStringLiteral("约束条件 - 性能指标约束"), {
            { QStringLiteral("空载损耗标准(W)"),
              QString::number(m_params.noLoadLossStd_W) },
            { QStringLiteral("空载损耗允许偏差(%)"),
              QString::number(m_params.noLoadLossMaxDev_pct) },
            { QStringLiteral("负载损耗标准(W)"),
              QString::number(m_params.loadLossStd_W) },
            { QStringLiteral("负载损耗允许偏差(%)"),
              QString::number(m_params.loadLossMaxDev_pct) },
            { QStringLiteral("总损耗标准(W)"),
              QString::number(m_params.totalLossStd_W) },
            { QStringLiteral("总损耗允许偏差(%)"),
              QString::number(m_params.totalLossMaxDev_pct) },
            { QStringLiteral("阻抗电压标准(%)"),
              QString::number(m_params.impedanceVoltageStd_pct) },
            { QStringLiteral("阻抗电压允许偏差(%)"),
              QStringLiteral("-%1 / +%2")
                  .arg(QString::number(m_params.impedanceVoltageMinDev_pct),
                       QString::number(m_params.impedanceVoltageMaxDev_pct)) },
            { QStringLiteral("空载电流标准(%)"),
              QString::number(m_params.noLoadCurrentStd_pct) },
            { QStringLiteral("空载电流允许偏差(%)"),
              QString::number(m_params.noLoadCurrentMaxDev_pct) },
            { QStringLiteral("温升限值(K)"),
              QStringLiteral("油顶层 %1 / 高压 %2 / 低压 %3")
                  .arg(QString::number(m_params.oilTopTempRise_K),
                       QString::number(m_params.hvCoilTempRise_K),
                       QString::number(m_params.lvCoilTempRise_K)) },
        });
        break;
    }
    case 5: {  // 初始化信息（汇总以上各项，寻优前核对）
        makeDialog(QStringLiteral("初始化信息 - 汇总确认"), {
            { QStringLiteral("产品结构"),
              coreTypeStr() + QStringLiteral(" / ") + coreShapeStr() +
                  QStringLiteral(" / ") + windingStr() },
            { QStringLiteral("材料"), m_calcInput.steelGrade },
            { QStringLiteral("设计变量基准"),
              QStringLiteral("D%1mm / N2=%2")
                  .arg(QString::number(m_calcInput.coreDiameter_mm),
                       QString::number(m_calcInput.lvTurns)) },
            { QStringLiteral("寻优方式"), QStringLiteral("网格搜索（范围/步长见「循环参数」组）") },
            { QStringLiteral("约束条件"), QStringLiteral("损耗/阻抗/温升超差剔除") },
            { QStringLiteral("核对结果"), m_hasResult
                  ? QStringLiteral("已有计算结果，可直接寻优或重新核对")
                  : QStringLiteral("建议先运行快速计算验证基准方案") },
        });
        break;
    }
    default:
        break;
    }
}

// 循环参数编辑对话框：网格搜索范围/步长（QSettings 持久化，取消不保存）
std::optional<OptimizationSettings> EnterCalcPage::showLoopParamsDialog()
{
    const OptimizationSettings cur = loadOptimizeSettings();

    auto *dlg = new QDialog(this);
    dlg->setWindowTitle(QStringLiteral("循环参数 - 寻优计算设置"));
    dlg->setModal(true);
    dlg->resize(950, 680);
    auto *layout = new QVBoxLayout(dlg);
    layout->setContentsMargins(12, 12, 12, 12);

    auto *notes = new QLabel(QStringLiteral("目标：在已启用约束通过的候选中，使本轮价格口径下材料合计最低。\n")
        + CostBasisNotes::engine()
        + QStringLiteral("\n订单容量、电压、联结组别、性能标准与偏差保持不变；保留单轮及一轮细搜，新增多轮细化。"
                         "\n低压箔尺寸及高压扁线宽/厚为设计尺寸搜索，非库存选型，制造规格仍需核对。"
                         "\n扁线宽=厚组合预检剔除。圆线请关闭高压宽/厚参与，使用圆线规格按表内相邻档搜索，表端不补档。"), dlg);
    notes->setWordWrap(true);
    layout->addWidget(notes);
    auto *mode = new QComboBox(dlg);
    mode->addItem(QStringLiteral("单轮网格（原模式）"), int(OptimizationSettings::Exhaustive));
    mode->addItem(QStringLiteral("粗搜＋一轮细搜（最低成本3个可行中心）"), int(OptimizationSettings::CoarseFine));
    mode->addItem(QStringLiteral("粗搜＋多轮细化（逐轮选取最低成本3个可行中心）"), int(OptimizationSettings::MultiRound));
    const int modeIndex = mode->findData(int(cur.method));
    if (modeIndex < 0) {
        mode->addItem(QStringLiteral("无效历史模式，请重新选择"), int(cur.method));
        mode->setCurrentIndex(mode->count() - 1);
    } else mode->setCurrentIndex(modeIndex);
    layout->addWidget(mode);
    auto *roundsLayout = new QHBoxLayout;
    auto *roundLabel = new QLabel(QStringLiteral("最大细搜轮数（不含粗搜）："), dlg);
    roundsLayout->addWidget(roundLabel);
    auto *roundSpin = new QSpinBox(dlg);
    roundSpin->setRange(1, OptimizationSettings::maximumFineRounds);
    roundSpin->setValue(cur.maxFineRounds);
    roundSpin->setSuffix(QStringLiteral(" 轮"));
    roundsLayout->addWidget(roundSpin);
    roundsLayout->addStretch();
    layout->addLayout(roundsLayout);
    auto coverage = std::make_shared<OptimizationSettings>(cur);
    auto *coverageLayout = new QHBoxLayout;
    auto *budgetSpin = new QSpinBox(dlg);
    budgetSpin->setRange(1000, 10000000);
    budgetSpin->setSingleStep(10000);
    budgetSpin->setValue(cur.combinationBudget);
    budgetSpin->setGroupSeparatorShown(true);
    coverageLayout->addWidget(new QLabel(QStringLiteral("总处理预算："), dlg));
    coverageLayout->addWidget(budgetSpin);
    auto *enhancedCheck = new QCheckBox(QStringLiteral("增强搜索覆盖"), dlg);
    enhancedCheck->setChecked(cur.enhancedCoverage);
    coverageLayout->addWidget(enhancedCheck);
    auto *coverageButton = new QPushButton(QStringLiteral("中心／扩展硬边界／企业工艺…"), dlg);
    coverageLayout->addWidget(coverageButton);
    coverageLayout->addStretch();
    layout->addLayout(coverageLayout);
    auto *fineNotes = new QLabel(QStringLiteral("细搜：连续尺寸步长减半、中心左右各1档；匝数/层数仍为整数1档，圆线仅表内相邻1档。"
        "不超出原边界，固定量不变，跨轮重复不重算。多轮模式每轮再减半；连续2轮改善不足0.01%或无新增组合时停止。"
        "无粗搜可行方案不进入细搜；局部细化不保证全局最优。"), dlg);
    fineNotes->setWordWrap(true);
    layout->addWidget(fineNotes);
    const CalcInput base = m_calcInput;
    auto *steelLayout = new QHBoxLayout;
    auto *steelCheck = new QCheckBox(QStringLiteral("硅钢牌号参与寻优"), dlg);
    steelCheck->setChecked(cur.searchSteelGrade);
    auto *steelButton = new QPushButton(QStringLiteral("候选牌号及单价…"), dlg);
    auto *steelLabel = new QLabel(dlg);
    steelLabel->setWordWrap(true);
    steelLayout->addWidget(steelCheck);
    steelLayout->addWidget(steelButton);
    steelLayout->addWidget(steelLabel, 1);
    layout->addLayout(steelLayout);
    auto *priceMode = new QComboBox(dlg);
    priceMode->addItem(QStringLiteral("默认价（已对应牌号按厂家取价）"), int(OptimizationSettings::BuiltInSteelPrice));
    priceMode->addItem(QStringLiteral("按牌号自定义硅钢价（其他材料定价独立设置）"), int(OptimizationSettings::CustomSteelPrices));
    int priceIndex = priceMode->findData(int(cur.steelPricing));
    if (priceIndex < 0) {
        priceMode->addItem(QStringLiteral("无效价格模式，请重新选择"), int(cur.steelPricing));
        priceIndex = priceMode->count() - 1;
    }
    priceMode->setCurrentIndex(priceIndex);
    layout->addWidget(priceMode);
    auto *steelNote = new QLabel(QStringLiteral("自定义模式需显式填写每个参与牌号价格；价格随候选冻结，报价页仍独立、不自动同步。片厚随牌号联动；细搜为全体最低成本3中心，不保证每个牌号都细搜。"), dlg);
    steelNote->setWordWrap(true);
    layout->addWidget(steelNote);
    auto gradeChoices = std::make_shared<QStringList>(cur.selectedSteelGrades);
    auto priceTexts = std::make_shared<QMap<QString, QString>>(cur.steelGradePriceTexts);
    auto materialTexts = std::make_shared<QStringList>(cur.materialPriceTexts);
    auto *materialLayout = new QHBoxLayout;
    auto *materialCheck = new QCheckBox(QStringLiteral("自定义铜/铝/油/油箱基价"), dlg);
    materialCheck->setChecked(cur.materialPrices.custom);
    auto *materialButton = new QPushButton(QStringLiteral("其他材料基价…"), dlg);
    auto *materialLabel = new QLabel(dlg);
    materialLayout->addWidget(materialCheck);
    materialLayout->addWidget(materialButton);
    materialLayout->addWidget(materialLabel, 1);
    layout->addLayout(materialLayout);
    auto *form = new QTableWidget(10, 5, dlg);
    form->setHorizontalHeaderLabels({QStringLiteral("搜索变量"),
        QStringLiteral("参与寻优"), QStringLiteral("步长"), QStringLiteral("范围(±N步)"),
        QStringLiteral("实际下界 ～ 上界")});
    form->verticalHeader()->setVisible(false);
    form->horizontalHeader()->setStretchLastSection(true);
    form->setColumnWidth(0, 130);
    form->setColumnWidth(1, 90);
    form->setColumnWidth(2, 120);
    form->setColumnWidth(3, 110);
    form->setEditTriggers(QAbstractItemView::NoEditTriggers);
    form->setSelectionBehavior(QAbstractItemView::SelectRows);
    form->setAlternatingRowColors(true);

    const struct {
        const char *label;
        double stepValue;
        int rangeValue;
    } rows[] = {
        { "铁芯直径(mm)", cur.diaStep_mm, cur.diaRange },
        { "直线段长(mm)", cur.straightStep_mm, cur.straightRange },
        { "低压匝数", 1.0, cur.lvTurnsRange },
        { "高压总层数 W12", 1.0, cur.hvTplRange },
        { "低压箔厚(mm)", cur.lvFoilThickStep_mm, cur.lvFoilThickRange },
        { "低压箔宽(mm)", cur.lvFoilWidthStep_mm, cur.lvFoilWidthRange },
        { "高压裸线宽(mm)", cur.hvBareWidthStep_mm, cur.hvBareWidthRange },
        { "高压裸线厚(mm)", cur.hvBareThickStep_mm, cur.hvBareThickRange },
        { "高压圆线规格", 1.0, cur.hvRoundWireRange },
        { "主油道宽(mm)", cur.mainDuctStep_mm, cur.mainDuctRange },
    };
    QVector<QDoubleSpinBox *> stepSpins(10, nullptr);
    QVector<QSpinBox *> rangeSpins;
    QVector<QCheckBox *> searchChecks;
    const bool enabled[] = {cur.searchDiameter, cur.searchStraight, cur.searchLvTurns, cur.searchHvLayers,
                            cur.searchLvFoilThick, cur.searchLvFoilWidth, cur.searchHvBareWidth, cur.searchHvBareThick,
                            cur.searchHvRoundWire, cur.searchMainDuct};
    for (int i = 0; i < 10; ++i) {
        form->setItem(i, 0, new QTableWidgetItem(QString::fromUtf8(rows[i].label)));
        auto *check = new QCheckBox(QStringLiteral("参与"), dlg);
        check->setChecked(enabled[i]);
        form->setCellWidget(i, 1, check);
        searchChecks.append(check);
        form->setItem(i, 4, new QTableWidgetItem());

        if (i < 2 || (i >= 4 && i < 8) || i == 9) {   // 尺寸类步长可编辑；圆线仅按表内档
            auto *stepSpin = new QDoubleSpinBox(dlg);
            const bool fineStep = i == 4 || i == 6 || i == 7;
            stepSpin->setDecimals(fineStep ? 2 : 1);
            stepSpin->setRange(i == 9 ? 0.1 : (fineStep ? 0.01 : 1.0), i == 9 ? 5.0 : (fineStep ? 1.0 : 50.0));
            stepSpin->setSingleStep(i == 9 ? 0.1 : (fineStep ? 0.01 : 0.5));
            stepSpin->setValue(rows[i].stepValue);
            stepSpin->setSuffix(QStringLiteral(" mm"));
            form->setCellWidget(i, 2, stepSpin);
            stepSpins[i] = stepSpin;
        } else {       // 匝数步长固定为 1（文本展示）
            form->setItem(i, 2, new QTableWidgetItem(i == 8 ? QStringLiteral("表内相邻1档") : QStringLiteral("1")));
        }

        auto *rangeSpin = new QSpinBox(dlg);
        rangeSpin->setRange(0, 5);
        if (i == 8) rangeSpin->setSuffix(QStringLiteral(" 档"));
        rangeSpin->setValue(rows[i].rangeValue);
        form->setCellWidget(i, 3, rangeSpin);
        rangeSpins.append(rangeSpin);
    }
    layout->addWidget(form, 1);

    // 组合数实时预览
    auto *comboLabel = new QLabel(dlg);
    const auto gather = [cur, coverage, budgetSpin, enhancedCheck, base, mode, roundSpin, steelCheck, gradeChoices, priceMode, priceTexts,
                         materialCheck, materialTexts, stepSpins, rangeSpins, searchChecks]() {
        OptimizationSettings s = cur;
        s.combinationBudget = budgetSpin->value();
        s.enhancedCoverage = enhancedCheck->isChecked();
        s.centerLimit = coverage->centerLimit;
        s.expandCoverage = coverage->expandCoverage;
        s.maxExpansionRounds = coverage->maxExpansionRounds;
        s.hardMinimumTexts = coverage->hardMinimumTexts;
        s.hardMaximumTexts = coverage->hardMaximumTexts;
        s.craftConstraints = coverage->craftConstraints;
        s.method = static_cast<OptimizationSettings::Method>(mode->currentData().toInt());
        s.maxFineRounds = roundSpin->value();
        s.searchSteelGrade = steelCheck->isChecked();
        s.selectedSteelGrades = *gradeChoices;
        s.steelPricing = static_cast<OptimizationSettings::SteelPricing>(priceMode->currentData().toInt());
        s.steelGradePriceTexts = *priceTexts;
        s.materialPriceTexts = *materialTexts;
        s.materialPrices = MaterialPrices::fromTexts(materialCheck->isChecked(), *materialTexts);
        s.steelGradePrices.clear();
        for (auto it = priceTexts->cbegin(); it != priceTexts->cend(); ++it) {
            bool ok = false;
            const double price = it.value().trimmed().toDouble(&ok);
            s.steelGradePrices[it.key()] = ok ? price : std::numeric_limits<double>::quiet_NaN();
        }
        s.diaStep_mm = stepSpins[0]->value();
        s.straightStep_mm = stepSpins[1]->value();
        s.diaRange = rangeSpins[0]->value();
        s.straightRange = rangeSpins[1]->value();
        s.lvTurnsRange = rangeSpins[2]->value();
        s.hvTplRange = rangeSpins[3]->value();
        s.searchDiameter = searchChecks[0]->isChecked();
        s.searchStraight = searchChecks[1]->isChecked();
        s.searchLvTurns = searchChecks[2]->isChecked();
        s.searchHvLayers = searchChecks[3]->isChecked();
        s.lvFoilThickStep_mm = stepSpins[4]->value();
        s.lvFoilWidthStep_mm = stepSpins[5]->value();
        s.lvFoilThickRange = rangeSpins[4]->value();
        s.lvFoilWidthRange = rangeSpins[5]->value();
        s.searchLvFoilThick = searchChecks[4]->isChecked();
        s.searchLvFoilWidth = searchChecks[5]->isChecked();
        s.hvBareWidthStep_mm = stepSpins[6]->value();
        s.hvBareThickStep_mm = stepSpins[7]->value();
        s.hvBareWidthRange = rangeSpins[6]->value();
        s.hvBareThickRange = rangeSpins[7]->value();
        s.searchHvBareWidth = searchChecks[6]->isChecked();
        s.searchHvBareThick = searchChecks[7]->isChecked();
        s.searchHvRoundWire = searchChecks[8]->isChecked();
        s.hvRoundWireRange = rangeSpins[8]->value();
        s.searchMainDuct = searchChecks[9]->isChecked();
        s.mainDuctStep_mm = stepSpins[9]->value();
        s.mainDuctRange = rangeSpins[9]->value();
        prepareRoundWireSearch(s, base);
        prepareSteelGradeSearch(s);
        return s;
    };
    const auto updateCombo = [comboLabel, form, base, gather, roundSpin, roundLabel, steelButton, steelLabel, fineNotes, steelNote,
                              materialButton, materialLabel, rangeSpins, stepSpins, searchChecks]() {
        const auto s = gather();
        roundLabel->setText(s.enhancedCoverage ? QStringLiteral("每个区域最大细搜轮数（不含粗搜／扩展）：")
                                               : QStringLiteral("最大细搜轮数（不含粗搜）："));
        fineNotes->setText(s.enhancedCoverage
            ? QStringLiteral("增强：中心池与展示池分离；连续尺寸局部细化，整数／圆线不插值。每次扩展后重新局部细化（至少一轮），轮数按每个区域计。只有开启扩展并填写硬边界才探索触边方向；局部低改善不取消允许的后续扩展，不证明全局最优。")
            : QStringLiteral("细搜：连续尺寸逐轮减半，中心左右各1档；匝数／层数仍整数1档，圆线仅表内相邻档。不超原范围，跨轮不重算；连续2轮改善不足0.01%或无新增点停止，不保证全局最优。"));
        steelNote->setText(s.enhancedCoverage
            ? QStringLiteral("价格与片厚按牌号冻结；增强细搜先覆盖可行牌号代表，再补尺寸区域。中心池每牌号上限256；未获中心和池裁剪见报告，不宣称全部区域均已覆盖。")
            : QStringLiteral("自定义模式须填写参与牌号价格；价格随候选冻结，报价页独立。片厚随牌号联动；原细搜取全体最低成本3个中心，不保证每个牌号均细搜。"));
        materialButton->setEnabled(s.materialPrices.custom);
        materialLabel->setText(s.materialPrices.custom
            ? QStringLiteral("自定义（元/kg）：铜%1 / 铝%2 / 油%3 / 油箱%4")
                .arg(s.materialPriceTexts.value(0), s.materialPriceTexts.value(1),
                     s.materialPriceTexts.value(2), s.materialPriceTexts.value(3))
            : QStringLiteral("内置基价：60 / 60 / 10 / 9元/kg"));
        materialLabel->setToolTip(s.materialPrices.description());
        steelButton->setEnabled(s.searchSteelGrade || s.steelPricing == OptimizationSettings::CustomSteelPrices);
        steelLabel->setText(s.searchSteelGrade
            ? QStringLiteral("已选%1个；有效参与%2个").arg(s.selectedSteelGrades.size()).arg(s.steelGrades.size())
            : QStringLiteral("固定：%1（片厚%2 mm）").arg(base.steelGrade).arg(CalcInput::thicknessFromSteelGrade(base.steelGrade)));
        steelLabel->setToolTip(s.selectedSteelGrades.join(QStringLiteral("、")));
        roundSpin->setEnabled(s.method == OptimizationSettings::MultiRound);
        const double values[] = {base.coreDiameter_mm, base.coreStraight_mm,
                                double(base.lvTurns), double(base.hvTurnsPerLayer), base.lvFoilThick_mm, base.lvFoilWidth_mm,
                                base.hvBareWidth_mm, base.hvBareThick_mm};
        const double steps[] = {s.diaStep_mm, s.straightStep_mm, 1.0, 1.0, s.lvFoilThickStep_mm, s.lvFoilWidthStep_mm,
                               s.hvBareWidthStep_mm, s.hvBareThickStep_mm};
        for (int i = 0; i < 8; ++i) {
            const bool search = searchChecks[i]->isChecked();
            rangeSpins[i]->setEnabled(search);
            if (stepSpins[i]) stepSpins[i]->setEnabled(search);
            const double span = search ? rangeSpins[i]->value() * steps[i] : 0.0;
            form->item(i, 4)->setText(QStringLiteral("%1 ～ %2%3")
                .arg(QString::number(values[i] - span, 'g', 12),
                     QString::number(values[i] + span, 'g', 12), search ? QString() : QStringLiteral("（固定）")));
            if (i >= 6 && s.searchHvRoundWire && !s.hvRoundWireDiameters.isEmpty())
                form->item(i, 4)->setText(QStringLiteral("由圆线规格同步直径"));
        }
        rangeSpins[8]->setEnabled(searchChecks[8]->isChecked());
        QStringList roundNames;
        for (double diameter : s.hvRoundWireDiameters)
            roundNames << PerformanceCriteria::valueText(diameter);
        form->item(8, 4)->setText(s.searchHvRoundWire
            ? (roundNames.isEmpty() ? QStringLiteral("无有效规格")
                                   : QStringLiteral("%1 ～ %2（%3档）").arg(roundNames.first(), roundNames.last()).arg(roundNames.size()))
            : (base.isRoundHighVoltageWire() ? QStringLiteral("%1（固定）").arg(base.hvBareWidth_mm) : QStringLiteral("仅圆线基准可参与")));
        form->item(8, 4)->setToolTip(roundNames.join(QStringLiteral("、")));
        const bool duct = s.searchMainDuct;
        rangeSpins[9]->setEnabled(duct);
        stepSpins[9]->setEnabled(duct);
        const double ductSpan = duct ? s.mainDuctRange * s.mainDuctStep_mm : 0.0;
        form->item(9, 4)->setText(QStringLiteral("%1 ～ %2%3")
            .arg(base.mainDuctWidth_mm - ductSpan).arg(base.mainDuctWidth_mm + ductSpan)
            .arg(duct ? QString() : QStringLiteral("（固定）")));
        const QString error = s.validationError(base);
        comboLabel->setText(QStringLiteral("首轮计划：%1；处理预算%2；%5；不勾选即固定。%3%4")
            .arg(s.plannedCount()).arg(s.combinationBudget)
            .arg(roundNames.isEmpty() ? QString() : QStringLiteral("\n圆线实际直径(mm)：") + roundNames.join(QStringLiteral("、")))
            .arg(error.isEmpty() ? QString() : QStringLiteral("\n") + error)
            .arg(s.enhancedCoverage ? QStringLiteral("增强：实际处理达到预算即停止，保留最低成本5000个")
                : QStringLiteral("原模式保守计划≤%1，未扣重复与裁剪").arg(s.runUpperBound())));
        if (s.searchSteelGrade && !s.steelGrades.isEmpty())
            comboLabel->setText(comboLabel->text() + QStringLiteral("\n冻结候选牌号：") + s.steelGrades.join(QStringLiteral("、")));
        comboLabel->setText(comboLabel->text() + (s.steelPricing == OptimizationSettings::CustomSteelPrices
            ? QStringLiteral("\n本轮将冻结各牌号自定义硅钢价。")
            : QStringLiteral("\n本轮按牌号采用默认硅钢价。")));
        comboLabel->setToolTip(s.materialPrices.description());
        comboLabel->setText(comboLabel->text() + QLatin1Char('\n') + s.craftConstraints.description());
    };
    for (auto *spin : rangeSpins) {
        connect(spin, &QSpinBox::valueChanged, updateCombo);
    }
    for (auto *spin : stepSpins) if (spin) connect(spin, &QDoubleSpinBox::valueChanged, updateCombo);
    for (auto *check : searchChecks) connect(check, &QCheckBox::toggled, updateCombo);
    connect(mode, &QComboBox::currentIndexChanged, updateCombo);
    connect(roundSpin, &QSpinBox::valueChanged, updateCombo);
    connect(budgetSpin, &QSpinBox::valueChanged, updateCombo);
    connect(enhancedCheck, &QCheckBox::toggled, updateCombo);
    connect(coverageButton, &QPushButton::clicked, dlg, [=]() {
        const auto result = SearchCoverageSettings::edit(dlg, gather(), base);
        if (result) { *coverage = *result; updateCombo(); }
    });
    connect(steelCheck, &QCheckBox::toggled, updateCombo);
    connect(priceMode, &QComboBox::currentIndexChanged, updateCombo);
    connect(materialCheck, &QCheckBox::toggled, updateCombo);
    connect(materialButton, &QPushButton::clicked, dlg, [dlg, materialTexts, updateCombo]() {
        QDialog selector(dlg);
        selector.setWindowTitle(QStringLiteral("寻优其他材料基价（非报价）"));
        auto *priceLayout = new QVBoxLayout(&selector);
        auto *hint = new QLabel(QStringLiteral("四项均须为大于0、不超过99999元/kg的有效数值。首次60/60/10/9是原计算单基价，不是市场价格。\n"
            "铜、铝输入基价，不是成品导线价：原加工加价、损耗系数和舍入继续保留。报价页独立，不自动同步。"), &selector);
        hint->setWordWrap(true);
        priceLayout->addWidget(hint);
        auto *priceForm = new QFormLayout;
        const QStringList names{QStringLiteral("铜基价（元/kg）："), QStringLiteral("铝基价（元/kg）："),
                                QStringLiteral("绝缘油单价（元/kg）："), QStringLiteral("油箱钢材单价（元/kg）：")};
        QVector<QLineEdit *> edits;
        for (int i = 0; i < 4; ++i) {
            auto *edit = new QLineEdit(materialTexts->value(i), &selector);
            edit->setPlaceholderText(QStringLiteral("必填，不自动回退"));
            priceForm->addRow(names[i], edit);
            edits.append(edit);
        }
        priceLayout->addLayout(priceForm);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &selector);
        priceLayout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &selector, [&selector, materialTexts, edits]() {
            QStringList texts;
            for (auto *edit : edits) texts.append(edit->text());
            const auto error = MaterialPrices::fromTexts(true, texts).validationError();
            if (!error.isEmpty()) {
                QMessageBox::warning(&selector, QStringLiteral("材料基价无效"), error);
                return;
            }
            *materialTexts = texts;
            selector.accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, &selector, &QDialog::reject);
        selector.resize(560, 280);
        if (selector.exec() == QDialog::Accepted) updateCombo();
    });
    connect(steelButton, &QPushButton::clicked, dlg, [dlg, base, steelCheck, priceMode, gradeChoices, priceTexts, updateCombo]() {
        auto &db = DesignDatabase::instance();
        if (!db.isLoaded() && !db.load()) {
            QMessageBox::warning(dlg, QStringLiteral("硅钢曲线加载失败"), db.lastError());
            return;
        }
        QDialog selector(dlg);
        selector.setWindowTitle(QStringLiteral("候选硅钢牌号及寻优单价"));
        selector.resize(740, 460);
        QVBoxLayout selectorLayout(&selector);
        const bool search = steelCheck->isChecked();
        const bool custom = priceMode->currentData().toInt() == int(OptimizationSettings::CustomSteelPrices);
        auto *hint = new QLabel(search
            ? QStringLiteral("显式勾选候选，失效旧选择需取消。自定义模式填写正单价（元/kg），空值不自动套17。")
            : QStringLiteral("牌号搜索关闭，仅固定当前设计牌号；可填写当前牌号单价，不改原候选选择。"), &selector);
        hint->setWordWrap(true);
        selectorLayout.addWidget(hint);
        auto *list = new QTableWidget(0, 3, &selector);
        list->setHorizontalHeaderLabels({QStringLiteral("参与牌号"), QStringLiteral("片厚/曲线范围"), QStringLiteral("自定义单价(元/kg)")});
        list->verticalHeader()->hide();
        list->horizontalHeader()->setStretchLastSection(true);
        list->setColumnWidth(0, 210);
        list->setColumnWidth(1, 240);
        list->setEditTriggers(QAbstractItemView::NoEditTriggers);
        const auto addEntry = [list, search, custom, base, gradeChoices, priceTexts](
                                  const QString &name, const QString &detail, bool available = true) {
            const int row = list->rowCount();
            list->insertRow(row);
            auto *entry = new QTableWidgetItem(name);
            entry->setData(Qt::UserRole, name);
            const bool checked = search
                ? std::any_of(gradeChoices->cbegin(), gradeChoices->cend(), [&name](const QString &choice) {
                    return CalcInput::canonicalSteelGrade(choice) == CalcInput::canonicalSteelGrade(name);
                }) : CalcInput::canonicalSteelGrade(name) == CalcInput::canonicalSteelGrade(base.steelGrade);
            entry->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable
                | (search && (available || checked) ? Qt::ItemIsUserCheckable : Qt::NoItemFlags));
            entry->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
            list->setItem(row, 0, entry);
            list->setItem(row, 1, new QTableWidgetItem(detail));
            auto *edit = new QLineEdit(list);
            edit->setPlaceholderText(QStringLiteral("未填，自定义模式必填"));
            edit->setText(priceTexts->value(CalcInput::canonicalSteelGrade(name)));
            edit->setEnabled(custom && checked);
            list->setCellWidget(row, 2, edit);
        };
        QSet<QString> displayed;
        for (const auto &grade : db.steelGradeChoices()) {
            displayed.insert(grade);
            const auto error = steelGradeSearchError(db, grade);
            if (!error.isEmpty()) {
                addEntry(grade, QStringLiteral("曲线资料待补或待核对"), false);
                list->item(list->rowCount() - 1, 0)->setToolTip(error);
                continue;
            }
            double minT = 0.0, maxT = 0.0;
            db.steelMagnetizationRange(grade, minT, maxT);
            addEntry(grade, QStringLiteral("%1 mm | VA/kg：%2～%3 T")
                .arg(CalcInput::thicknessFromSteelGrade(grade)).arg(minT).arg(maxT));
        }
        for (const auto &old : *gradeChoices) {
            const auto canonical = CalcInput::canonicalSteelGrade(old);
            if (displayed.contains(canonical)) continue;
            displayed.insert(canonical);
            addEntry(old, QStringLiteral("失效选择，请取消勾选"));
            list->item(list->rowCount() - 1, 0)->setToolTip(steelGradeSearchError(db, old));
        }
        if (!search && !displayed.contains(CalcInput::canonicalSteelGrade(base.steelGrade)))
            addEntry(base.steelGrade, QStringLiteral("当前固定牌号，仍须通过计算入口校验"));
        connect(list, &QTableWidget::itemChanged, list, [list, custom](QTableWidgetItem *entry) {
            if (entry->column() != 0) return;
            if (auto *edit = qobject_cast<QLineEdit *>(list->cellWidget(entry->row(), 2)))
                edit->setEnabled(custom && entry->checkState() == Qt::Checked);
        });
        selectorLayout.addWidget(list, 1);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &selector);
        connect(buttons, &QDialogButtonBox::accepted, &selector, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &selector, &QDialog::reject);
        selectorLayout.addWidget(buttons);
        if (selector.exec() == QDialog::Accepted) {
            if (search) gradeChoices->clear();
            for (int i = 0; i < list->rowCount(); ++i) {
                const QString name = list->item(i, 0)->data(Qt::UserRole).toString();
                if (search && list->item(i, 0)->checkState() == Qt::Checked) gradeChoices->append(name);
                const auto *edit = qobject_cast<QLineEdit *>(list->cellWidget(i, 2));
                if (edit) (*priceTexts)[CalcInput::canonicalSteelGrade(name)] = edit->text();
            }
            updateCombo();
        }
    });
    comboLabel->setWordWrap(true);
    updateCombo();
    layout->addWidget(comboLabel, 0, Qt::AlignCenter);

    // 保存/取消
    auto *btnBox = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dlg);
    btnBox->button(QDialogButtonBox::Ok)->setText(QStringLiteral("保存"));
    btnBox->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    connect(btnBox, &QDialogButtonBox::accepted, dlg, [this, dlg, base, gather, budgetSpin, roundSpin, stepSpins, rangeSpins, searchChecks]() {
        if (!budgetSpin->hasAcceptableInput()) {
            QMessageBox::warning(dlg, QStringLiteral("搜索设置无效"), QStringLiteral("请完整输入1000至10000000的总处理预算。"));
            return;
        }
        if (gather().method == OptimizationSettings::MultiRound && !roundSpin->hasAcceptableInput()) {
            QMessageBox::warning(dlg, QStringLiteral("搜索设置无效"), QStringLiteral("请完整输入1至%1的最大细搜轮数。").arg(OptimizationSettings::maximumFineRounds));
            return;
        }
        for (int i = 0; i < 10; ++i) {
            if (searchChecks[i]->isChecked() && (!rangeSpins[i]->hasAcceptableInput()
                    || (stepSpins[i] && !stepSpins[i]->hasAcceptableInput()))) {
                QMessageBox::warning(dlg, QStringLiteral("搜索设置无效"), QStringLiteral("请完整输入有效步长和范围。"));
                return;
            }
        }
        const QString error = gather().validationError(base);
        if (!error.isEmpty()) {
            QMessageBox::warning(dlg, QStringLiteral("搜索设置无效"), error);
            return;
        }
        dlg->accept();
    });
    connect(btnBox, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    layout->addWidget(btnBox);

    const int rc = dlg->exec();
    std::optional<OptimizationSettings> result;
    if (rc == QDialog::Accepted) {
        const OptimizationSettings s = gather();
        saveOptimizeSettings(s);
        result = s;
    }
    dlg->deleteLater();
    return result;
}

OptimizationSettings EnterCalcPage::loadOptimizeSettings() const
{
    OptimizationSettings s;   // 默认值即历史硬编码行为
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "ZTF", "Designer");
    s.combinationBudget = settings.value("optimize/combinationBudget", s.combinationBudget).toInt();
    s.enhancedCoverage = settings.value("optimize/enhancedCoverage", false).toBool();
    s.centerLimit = settings.value("optimize/centerLimit", s.centerLimit).toInt();
    s.expandCoverage = settings.value("optimize/expandCoverage", false).toBool();
    s.maxExpansionRounds = settings.value("optimize/maxExpansionRounds", s.maxExpansionRounds).toInt();
    s.searchMainDuct = settings.value("optimize/searchMainDuct", false).toBool();
    s.mainDuctStep_mm = settings.value("optimize/mainDuctStep", s.mainDuctStep_mm).toDouble();
    s.mainDuctRange = settings.value("optimize/mainDuctRange", s.mainDuctRange).toInt();
    for (int i = 0; i < 9; ++i) {
        s.hardMinimumTexts[i] = settings.value(QStringLiteral("optimize/hardMinimum/%1").arg(i)).toString();
        s.hardMaximumTexts[i] = settings.value(QStringLiteral("optimize/hardMaximum/%1").arg(i)).toString();
    }
    s.craftConstraints.enabled = settings.value("optimize/craftEnabled", false).toBool();
    s.craftConstraints.minimumMainDuct_mm = settings.value("optimize/craftMinimumMainDuct", 0.0).toDouble();
    s.craftConstraints.source = settings.value("optimize/craftSource").toString();
    s.method = static_cast<OptimizationSettings::Method>(settings.value("optimize/searchMethod", int(s.method)).toInt());
    s.maxFineRounds = settings.value("optimize/maxFineRounds", s.maxFineRounds).toInt();
    s.diaStep_mm = settings.value("optimize/diaStep", s.diaStep_mm).toDouble();
    s.diaRange = settings.value("optimize/diaRange", s.diaRange).toInt();
    s.straightStep_mm = settings.value("optimize/straightStep", s.straightStep_mm).toDouble();
    s.straightRange = settings.value("optimize/straightRange", s.straightRange).toInt();
    s.lvTurnsRange = settings.value("optimize/lvTurnsRange", s.lvTurnsRange).toInt();
    s.hvTplRange = settings.value("optimize/hvTplRange", s.hvTplRange).toInt();
    s.searchDiameter = settings.value("optimize/searchDiameter", true).toBool();
    s.searchStraight = settings.value("optimize/searchStraight", true).toBool();
    s.searchLvTurns = settings.value("optimize/searchLvTurns", true).toBool();
    s.searchHvLayers = settings.value("optimize/searchHvLayers", true).toBool();
    s.lvFoilThickStep_mm = settings.value("optimize/lvFoilThickStep", s.lvFoilThickStep_mm).toDouble();
    s.lvFoilWidthStep_mm = settings.value("optimize/lvFoilWidthStep", s.lvFoilWidthStep_mm).toDouble();
    s.lvFoilThickRange = settings.value("optimize/lvFoilThickRange", s.lvFoilThickRange).toInt();
    s.lvFoilWidthRange = settings.value("optimize/lvFoilWidthRange", s.lvFoilWidthRange).toInt();
    s.searchLvFoilThick = settings.value("optimize/searchLvFoilThick", false).toBool();
    s.searchLvFoilWidth = settings.value("optimize/searchLvFoilWidth", false).toBool();
    s.hvBareWidthStep_mm = settings.value("optimize/hvBareWidthStep", s.hvBareWidthStep_mm).toDouble();
    s.hvBareThickStep_mm = settings.value("optimize/hvBareThickStep", s.hvBareThickStep_mm).toDouble();
    s.hvBareWidthRange = settings.value("optimize/hvBareWidthRange", s.hvBareWidthRange).toInt();
    s.hvBareThickRange = settings.value("optimize/hvBareThickRange", s.hvBareThickRange).toInt();
    s.searchHvBareWidth = settings.value("optimize/searchHvBareWidth", false).toBool();
    s.searchHvBareThick = settings.value("optimize/searchHvBareThick", false).toBool();
    s.searchHvRoundWire = settings.value("optimize/searchHvRoundWire", false).toBool();
    s.hvRoundWireRange = settings.value("optimize/hvRoundWireRange", s.hvRoundWireRange).toInt();
    s.searchSteelGrade = settings.value("optimize/searchSteelGrade", false).toBool();
    s.selectedSteelGrades = settings.value("optimize/selectedSteelGrades", QStringList{}).toStringList();
    s.steelPricing = static_cast<OptimizationSettings::SteelPricing>(settings.value("optimize/steelPricing", int(s.steelPricing)).toInt());
    const auto prices = settings.value("optimize/steelGradePriceTexts").toMap();
    s.materialPriceTexts = settings.value("optimize/materialPriceTexts", s.materialPriceTexts).toStringList();
    s.materialPrices = MaterialPrices::fromTexts(settings.value("optimize/customMaterialPrices", false).toBool(),
                                                s.materialPriceTexts);
    for (auto it = prices.cbegin(); it != prices.cend(); ++it) {
        const QString key = CalcInput::canonicalSteelGrade(it.key());
        s.steelGradePriceTexts[key] = it.value().toString();
        bool ok = false;
        const double value = it.value().toString().trimmed().toDouble(&ok);
        s.steelGradePrices[key] = ok ? value : std::numeric_limits<double>::quiet_NaN();
    }
    return s;
}

void EnterCalcPage::saveOptimizeSettings(const OptimizationSettings &s) const
{
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "ZTF", "Designer");
    settings.setValue("optimize/combinationBudget", s.combinationBudget);
    settings.setValue("optimize/enhancedCoverage", s.enhancedCoverage);
    settings.setValue("optimize/centerLimit", s.centerLimit);
    settings.setValue("optimize/expandCoverage", s.expandCoverage);
    settings.setValue("optimize/maxExpansionRounds", s.maxExpansionRounds);
    settings.setValue("optimize/searchMainDuct", s.searchMainDuct);
    settings.setValue("optimize/mainDuctStep", s.mainDuctStep_mm);
    settings.setValue("optimize/mainDuctRange", s.mainDuctRange);
    for (int i = 0; i < 9; ++i) {
        settings.setValue(QStringLiteral("optimize/hardMinimum/%1").arg(i), s.hardMinimumTexts[i]);
        settings.setValue(QStringLiteral("optimize/hardMaximum/%1").arg(i), s.hardMaximumTexts[i]);
    }
    settings.setValue("optimize/craftEnabled", s.craftConstraints.enabled);
    settings.setValue("optimize/craftMinimumMainDuct", s.craftConstraints.minimumMainDuct_mm);
    settings.setValue("optimize/craftSource", s.craftConstraints.source);
    settings.setValue("optimize/searchMethod", int(s.method));
    settings.setValue("optimize/maxFineRounds", s.maxFineRounds);
    settings.setValue("optimize/diaStep", s.diaStep_mm);
    settings.setValue("optimize/diaRange", s.diaRange);
    settings.setValue("optimize/straightStep", s.straightStep_mm);
    settings.setValue("optimize/straightRange", s.straightRange);
    settings.setValue("optimize/lvTurnsRange", s.lvTurnsRange);
    settings.setValue("optimize/hvTplRange", s.hvTplRange);
    settings.setValue("optimize/searchDiameter", s.searchDiameter);
    settings.setValue("optimize/searchStraight", s.searchStraight);
    settings.setValue("optimize/searchLvTurns", s.searchLvTurns);
    settings.setValue("optimize/searchHvLayers", s.searchHvLayers);
    settings.setValue("optimize/lvFoilThickStep", s.lvFoilThickStep_mm);
    settings.setValue("optimize/lvFoilWidthStep", s.lvFoilWidthStep_mm);
    settings.setValue("optimize/lvFoilThickRange", s.lvFoilThickRange);
    settings.setValue("optimize/lvFoilWidthRange", s.lvFoilWidthRange);
    settings.setValue("optimize/searchLvFoilThick", s.searchLvFoilThick);
    settings.setValue("optimize/searchLvFoilWidth", s.searchLvFoilWidth);
    settings.setValue("optimize/hvBareWidthStep", s.hvBareWidthStep_mm);
    settings.setValue("optimize/hvBareThickStep", s.hvBareThickStep_mm);
    settings.setValue("optimize/hvBareWidthRange", s.hvBareWidthRange);
    settings.setValue("optimize/hvBareThickRange", s.hvBareThickRange);
    settings.setValue("optimize/searchHvBareWidth", s.searchHvBareWidth);
    settings.setValue("optimize/searchHvBareThick", s.searchHvBareThick);
    settings.setValue("optimize/searchHvRoundWire", s.searchHvRoundWire);
    settings.setValue("optimize/hvRoundWireRange", s.hvRoundWireRange);
    settings.setValue("optimize/searchSteelGrade", s.searchSteelGrade);
    settings.setValue("optimize/selectedSteelGrades", s.selectedSteelGrades);
    settings.setValue("optimize/steelPricing", int(s.steelPricing));
    QVariantMap prices;
    for (auto it = s.steelGradePriceTexts.cbegin(); it != s.steelGradePriceTexts.cend(); ++it)
        prices.insert(it.key(), it.value());
    settings.setValue("optimize/steelGradePriceTexts", prices);
    settings.setValue("optimize/customMaterialPrices", s.materialPrices.custom);
    settings.setValue("optimize/materialPriceTexts", s.materialPriceTexts);
}

// 竖排"程序选择"导航按钮（点击返回主界面），三个 Tab 各自调用创建
QPushButton *EnterCalcPage::createNavButton(QWidget *parent)
{
    auto *btn = new QPushButton(QStringLiteral("程\n序\n选\n择"), parent);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setToolTip(QStringLiteral("返回主界面"));
    btn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    btn->setStyleSheet(
        "QPushButton { background: rgba(33, 115, 70,0.15); color: #185C37;"
        "border: none; border-right: 1px solid #D3DDD6; border-radius: 0px;"
        "font-size: 12px; padding: 4px; }"
        "QPushButton:hover { background: #217346; color: #FFFFFF; }");
    connect(btn, &QPushButton::clicked, this, &EnterCalcPage::dashboardRequested);
    return btn;
}

void EnterCalcPage::setupOptimizeTab()
{
    auto *tab = new QWidget();
    auto *layout = new QHBoxLayout(tab);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // 程序选择导航按钮，顶格放置于侧边栏左侧
    layout->addWidget(createNavButton(tab));

    // Left sidebar
    auto *sidebar = new SidebarPanel(tab);
    sidebar->addButton(QStringLiteral("选用推荐方案"), ":/icons/recommend.svg");
    sidebar->addButton(QStringLiteral("保存为我的方案"), ":/icons/save_scheme.svg");
    sidebar->addButton(QStringLiteral("从方案库中选择"), ":/icons/library.svg");
    sidebar->addButton(QStringLiteral("返回上一次方案"), ":/icons/undo.svg");
    sidebar->addButton(QStringLiteral("下一步"), ":/icons/enter_calc.svg");
    sidebar->addButton(QStringLiteral("取消"), ":/icons/stop.svg");
    // 前 4 个方案按钮接方案逻辑；取消按钮(index 5)返回优化计算参数设置页
    connect(sidebar, &SidebarPanel::buttonClicked, this, [this](int index) {
        if (index == 5) {
            emit navigateBack();
        } else if (index < 4) {
            onSchemeButtonClicked(index);
        }
    });
    layout->addWidget(sidebar);

    // Structure config table
    auto *table = new QTableWidget(tab);
    table->setColumnCount(4);
    table->setHorizontalHeaderLabels({"#", "结构名称", "选项", "备注"});
    table->verticalHeader()->setVisible(false);
    table->setAlternatingRowColors(true);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setColumnWidth(0, 44);   // 序号列：容纳两位数序号完整显示
    table->setColumnWidth(1, 180);
    table->setColumnWidth(2, 150);

    QStringList sections = {"变压器类型选择", "一 铁芯结构", "二 线圈结构", "三 装配结构", "四 工艺方案", "五 其他参数"};
    QVector<QStringList> items = {
        {"变压器类型:配电变压器"},
        {"铁芯结构形式:椭圆形", "铁扼结构形式:D形扼", "铁芯轭截面放大系数:1.0",
         "铁芯柱截面放大系数:1.0", "铁芯有效截面积系数:0.97"},
        {"绕组形式:双绕组", "低压线圈结构形式:箔绕", "高压线圈结构形式:多层圆筒",
         "低压线圈材料:铜", "高压线圈材料:铜", "线圈绝缘类型:标准绝缘"},
        {"带储油柜:是"},
        {"采用压包方案:否", "采用真空注油:是", "采用干燥处理:是", "采用热套工艺:否"},
        {"立体卷截面计算方式:按叠片", "铁芯叠片系数:0.97", "附加损耗系数:1.0",
         "杂散损耗系数:1.0", "温升计算方式:标准计算", "短路阻抗计算方式:标准计算"}
    };

    int row = 0;
    for (int s = 0; s < sections.size(); ++s) {
        table->insertRow(row);
        table->setItem(row, 0, new QTableWidgetItem(QString::number(row + 1)));
        auto *hdr = new QTableWidgetItem(sections[s]);
        QFont f = hdr->font(); f.setBold(true); hdr->setFont(f);
        hdr->setBackground(QColor("#DCEEDF"));
        table->setItem(row, 1, hdr);
        table->setSpan(row, 1, 1, 3);
        row++;
        for (const auto &item : items[s]) {
            auto parts = item.split(':');
            table->insertRow(row);
            table->setItem(row, 0, new QTableWidgetItem(QString::number(row + 1)));
            table->setItem(row, 1, new QTableWidgetItem(parts[0]));
            table->setItem(row, 2, new QTableWidgetItem(parts.size() > 1 ? parts[1] : ""));
            table->setItem(row, 3, new QTableWidgetItem(""));
            row++;
        }
    }

    // 主区分割：左结构配置表，右电磁计算结果面板
    auto *splitter = new QSplitter(Qt::Horizontal, tab);
    splitter->setHandleWidth(1);
    splitter->addWidget(table);
    m_emResultPanel = new EmResultPanel(splitter);
    splitter->addWidget(m_emResultPanel);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 3);
    splitter->setSizes({ 500, 700 });
    layout->addWidget(splitter, 1);
    m_stack->addWidget(tab);
}

void EnterCalcPage::setupSchemeTab()
{
    auto *tab = new QWidget();
    auto *outer = new QHBoxLayout(tab);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    // 程序选择导航按钮（返回主界面）
    outer->addWidget(createNavButton(tab));

    m_schemeTable = new SchemeTableWidget(tab);
    // 行内「选择」按钮：弹出方案参数弹窗，确认后由槽内 markRow 点亮按钮
    connect(m_schemeTable, &SchemeTableWidget::schemeSelected,
            this, &EnterCalcPage::onSchemeSelected);
    outer->addWidget(m_schemeTable, 1);
    m_stack->addWidget(tab);
}

void EnterCalcPage::setupPrintTab()
{
    auto *tab = new QWidget();
    auto *outer = new QHBoxLayout(tab);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    // 程序选择导航按钮（返回主界面）
    outer->addWidget(createNavButton(tab));

    m_printTable = new PrintTableWidget(tab);
    // 初始计算单延迟到 setCalcInput（进入页面同步设计变量时计算），
    // 构造时 m_calcInput 尚未同步，预计算会显示默认方案结果
    m_printTable->hide();
    m_printLayout = outer;
    m_stack->addWidget(tab);
}

void EnterCalcPage::updatePrintSheet(const TransformerParams &params, const CalcInput &input,
                                     const CalcResult &result)
{
    m_printTable->loadData(ElectromagneticEngine::buildPrintOutput(input, result));
    CalcResult detailed = result;
    if (!result.sheetDetailsSnapshotAvailable || !result.sheetLayoutSnapshotAvailable
        || result.calculationSheetDetailVersion < ElectromagneticEngine::SheetDetailVersion) {
        if (!m_engine.calcElectromagnetic(input, detailed, true) || !detailed.valid) {
            delete m_printSheet;
            m_printSheet = nullptr;
            m_statusBar->setText(QStringLiteral("计算单生成失败：") + detailed.error);
            return;
        }
    }
    delete m_printSheet;
    m_printSheet = new SchemeCalculationSheet(params, m_config, input, detailed,
        m_config.calcMode == StructureConfig::Professional, m_stack->widget(2));
    m_printSheet->setObjectName(QStringLiteral("outputCalculationSheet"));
    m_printSheet->setOutputMode();
    m_printLayout->addWidget(m_printSheet, 1);
}

void EnterCalcPage::resetCalculationInput(const CalcInput &input)
{
    m_optSummaryAvailable = false;
    if (m_optRunning) {
        m_discardOptimizationResults = true;
        m_optimizer->stop();
    }
    m_calcInput = input;
    m_config = calculationConfigForInput(m_config, input);
    m_config.coreShape = input.coreShape;
    m_config.yokeShape = input.yokeShape;
    m_lastInput = CalcInput{};
    m_lastParams = m_params;
    m_emResult = CalcResult{};
    m_hasResult = false;
    m_confirmedSchemeIdx = -1;
    m_schemeData.clear();
    m_schemeParams.clear();
    m_schemeTable->clearResults();
    m_emResultPanel->clearResult();
    m_statusBar->setText(QStringLiteral("已加载新参数，请重新计算"));
    // 进入计算页时刷新打印表初始计算单（当前设计变量的计算结果；
    // 快速计算/寻优完成后会由 onRunEmCalc 等用最新结果覆盖）
    if (!m_printTable) {
        return;   // 构造期间 Tab 未建完（正常流程不会发生）
    }
    m_printTable->setRowCount(0);
    delete m_printSheet;
    m_printSheet = nullptr;
}

void EnterCalcPage::setCalcInput(const CalcInput &input)
{
    resetCalculationInput(input);
    if (!m_printTable || !calculationScopeError(m_config, m_params, m_calcInput).isEmpty())
        return;
    CalcResult initResult;
    if (m_engine.calcElectromagnetic(m_calcInput, initResult) && initResult.valid) {
        updatePrintSheet(m_params, m_calcInput, initResult);
    }
}

void EnterCalcPage::onTabChanged(int index)
{
    m_optimizeRibbon->setVisible(index == 0);
    m_schemeRibbon->setVisible(index == 1);
    m_printRibbon->setVisible(index == 2);
    m_stack->setCurrentIndex(index);
}

void EnterCalcPage::onRunEmCalc()
{
    runEmCalcInput(m_calcInput);
}

void EnterCalcPage::runEmCalcInput(const CalcInput &candidate)
{
    if (m_optRunning) {
        QMessageBox::information(this, QStringLiteral("寻优进行中"),
            QStringLiteral("请先结束或停止本轮寻优，再快速计算或应用其他方案，避免混入本轮候选。"));
        return;
    }
    CalcInput input = candidate;
    const StructureConfig candidateConfig = calculationConfigForInput(m_config, input);
    const auto reportFailure = [this](const QString &title, const QString &reason) {
        const QString state = m_hasResult && m_emResult.valid
            ? QStringLiteral("本次未更新；仍保留上一次成功方案的结果、指标及打印数据。")
            : QStringLiteral("当前没有成功计算结果，本次未生成结果。 ");
        m_statusBar->setText(QStringLiteral("本次计算失败：%1 ｜ %2").arg(reason, state));
        QMessageBox::warning(this, title, reason + QStringLiteral("\n\n") + state);
    };
    // 侧栏方案库也走同一标准匹配/输入校验入口，不能绕过设计页。
    ParamTableWidget inputTable(this);
    inputTable.loadParamsForConfig(ParamTableWidget::paramsForInput(m_params, input),
        candidateConfig, input, candidateConfig.calcMode == StructureConfig::Professional);
    TransformerParams resultParams;
    QString inputError;
    if (!inputTable.collectForCalculation(resultParams, input, inputError)) {
        reportFailure(QStringLiteral("方案输入不可用"), inputError);
        return;
    }
    const QString scopeError = calculationScopeError(candidateConfig, resultParams, input);
    if (!scopeError.isEmpty()) {
        reportFailure(QStringLiteral("当前配置暂不支持"), scopeError);
        return;
    }
    CalcResult result;
    if (!m_engine.calcElectromagnetic(input, result) || !result.valid) {
        reportFailure(QStringLiteral("电磁计算"), result.error.isEmpty()
            ? QStringLiteral("电磁计算未成功，请核对设计参数。") : result.error);
        return;
    }
    // 成功前不修改任何已显示结果的来源；输入、指标、结果一起提交。
    m_confirmedSchemeIdx = -1;
    m_lastInput = input;
    m_emResult = result;
    m_hasResult = true;
    m_lastParams = resultParams;
    m_calcInput = input;
    m_config = candidateConfig;
    m_params = resultParams;

    // 结果面板 + 打印表 + 方案入库
    m_emResultPanel->loadResult(m_emResult);
    updatePrintSheet(resultParams, input, m_emResult);
    const int schemeIdx = appendScheme(input, m_emResult);
    m_schemeParams.insert(schemeIdx, resultParams);

    QString status = QStringLiteral(
        "电磁计算完成：空载损耗 %1 W | 负载损耗 %2 W | 阻抗电压 %3% | "
        "油面温升 %4 K | 总重 %5 kg | 本方案材料合计 %6 元")
        .arg(QString::number(m_emResult.core.noLoadLoss_W, 'f', 0),
             QString::number(m_emResult.winding.loadLoss_W, 'f', 0),
             QString::number(m_emResult.impedance.impedance_pct, 'f', 2),
             QString::number(m_emResult.thermal.oilRise_K, 'f', 1),
             QString::number(m_emResult.mass.totalWeight_kg, 'f', 0),
             QString::number(m_emResult.cost.materialCost, 'f', 0));

    // 约束校验：超差项追加提示（快速计算结果仍展示，仅提示不拦截）
    const SchemeConstraintsResult check = checkSchemeConstraints(resultParams, m_emResult);
    if (!check.passed) {
        status += QStringLiteral(" ｜ 注意：%1").arg(check.violations.join(QStringLiteral("，")));
    }
    if (!check.skippedChecks.isEmpty())
        status += QStringLiteral(" ｜ 未校核：") + check.skippedChecks.join(QStringLiteral("、"));
    m_statusBar->setText(status);
}

// 侧边栏方案按钮：应用方案到 m_calcInput 后立即重算（结果面板/打印表/方案表联动刷新）
void EnterCalcPage::onSchemeButtonClicked(int index)
{
    switch (index) {
    case 0: {  // 选用推荐方案（内置推荐表，只读无删除）
        QVector<SchemeStore::SchemeEntry> entries;
        for (const auto &s : RecommendSchemes::all()) {
            SchemeStore::SchemeEntry e;
            e.name = s.name;
            e.input = s.input;
            entries.append(e);
        }
        SchemePickDialog dlg(QStringLiteral("选用推荐方案"), entries, QString(), this);
        if (dlg.exec() == QDialog::Accepted && dlg.hasSelection()) {
            runEmCalcInput(dlg.selectedEntry().input);
        }
        break;
    }
    case 1: {  // 保存为我的方案（命名保存当前设计变量，同名提示覆盖）
        bool ok = false;
        const QString name = QInputDialog::getText(this,
            QStringLiteral("保存为我的方案"),
            QStringLiteral("方案名称："), QLineEdit::Normal,
            QStringLiteral("我的方案1"), &ok);
        if (!ok || name.trimmed().isEmpty()) {
            return;
        }
        QVector<SchemeStore::SchemeEntry> entries =
            SchemeStore::loadEntries(SchemeStore::mySchemesPath());
        for (int i = 0; i < entries.size(); ++i) {
            if (entries[i].name == name.trimmed()) {
                if (QMessageBox::question(this, QStringLiteral("方案已存在"),
                        QStringLiteral("方案库中已有同名方案「%1」，是否覆盖？").arg(name.trimmed()))
                        != QMessageBox::Yes) {
                    return;
                }
                entries.removeAt(i);
                break;
            }
        }
        SchemeStore::SchemeEntry e;
        e.name = name.trimmed();
        e.savedAt = QDateTime::currentDateTime();
        e.input = m_calcInput;
        entries.prepend(e);
        if (SchemeStore::saveEntries(SchemeStore::mySchemesPath(), entries)) {
            QMessageBox::information(this, QStringLiteral("保存成功"),
                QStringLiteral("方案「%1」已保存到我的方案库").arg(e.name));
        } else {
            QMessageBox::warning(this, QStringLiteral("保存失败"),
                QStringLiteral("无法写入方案库文件"));
        }
        break;
    }
    case 2: {  // 从方案库中选择（我的方案库，支持删除所选）
        QVector<SchemeStore::SchemeEntry> entries =
            SchemeStore::loadEntries(SchemeStore::mySchemesPath());
        if (entries.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("方案库为空"),
                QStringLiteral("暂无已保存方案，请先用「保存为我的方案」添加"));
            return;
        }
        SchemePickDialog dlg(QStringLiteral("从方案库中选择"), entries,
                             SchemeStore::mySchemesPath(), this);
        if (dlg.exec() == QDialog::Accepted && dlg.hasSelection()) {
            runEmCalcInput(dlg.selectedEntry().input);
        }
        break;
    }
    case 3: {  // 返回上一次方案（最近一次实际计算的输入）
        if (!m_hasResult) {
            QMessageBox::information(this, QStringLiteral("暂无记录"),
                QStringLiteral("还没有计算记录，请先执行计算"));
            return;
        }
        runEmCalcInput(m_lastInput);
        break;
    }
    default:
        break;
    }
}

// ---- 异步寻优 ----

void EnterCalcPage::onOptimizeStart()
{
    if (m_optRunning) {
        m_statusBar->setText(QStringLiteral("寻优正在进行中"));
        return;
    }
    CalcInput checkedInput = m_calcInput;
    TransformerParams checkedParams;
    ParamTableWidget inputTable(this);
    inputTable.loadParamsForConfig(ParamTableWidget::paramsForInput(m_params, checkedInput),
        m_config, checkedInput, m_config.calcMode == StructureConfig::Professional);
    QString inputError;
    if (!inputTable.collectForCalculation(checkedParams, checkedInput, inputError, false)) {
        QMessageBox::warning(this, QStringLiteral("寻优输入需核对"), inputError);
        return;
    }
    m_calcInput = checkedInput;
    m_params = checkedParams;
    const QString scopeError = calculationScopeError(m_config, m_params, m_calcInput);
    if (!scopeError.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("当前配置暂不支持"), scopeError);
        return;
    }
    OptimizationSettings preparedSettings = m_optSettings;
    prepareRoundWireSearch(preparedSettings, m_calcInput);
    prepareSteelGradeSearch(preparedSettings);
    const QString searchError = preparedSettings.validationError(m_calcInput);
    if (!searchError.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("搜索设置无效"), searchError);
        return;
    }
    // 新一轮寻优：清空方案表与方案数据缓存，从当前设计变量（参数设置页传入）出发网格搜索
    m_schemeTable->clearResults();
    m_schemeData.clear();
    m_schemeParams.clear();
    m_confirmedSchemeIdx = -1;
    m_optRunning = true;
    if (m_pauseBtn) {
        m_pauseBtn->setText(QStringLiteral("暂停计算"));
    }
    m_runningOptSettings = preparedSettings;
    m_runningOptInput = m_calcInput;
    m_runningOptParams = m_params;
    m_optSummaryAvailable = false;
    m_optSummary = {};
    m_optStage = 1;
    m_optProgressPercent = 0;
    m_optStagePlanned = m_runningOptSettings.plannedCount();
    m_optimizer->start(m_runningOptParams, m_config, m_runningOptInput, m_runningOptSettings);
    m_statusBar->setText(
        QStringLiteral("寻优已启动：订单与搜索设置已冻结，首轮共%1组合；"
                       "按已启用约束过滤，以本轮价格口径下材料合计最低选优（含油箱）。")
            .arg(m_runningOptSettings.plannedCount()));
}

void EnterCalcPage::onOptimizePause()
{
    if (!m_optRunning || !m_pauseBtn) {
        return;
    }
    const bool paused = (m_pauseBtn->text() == QStringLiteral("暂停计算"));
    if (paused) {
        m_optimizer->pause();
        m_pauseBtn->setText(QStringLiteral("继续计算"));
        m_statusBar->setText(QStringLiteral("寻优已暂停，点击\"继续计算\"恢复"));
    } else {
        m_optimizer->resume();
        m_pauseBtn->setText(QStringLiteral("暂停计算"));
        m_statusBar->setText(QStringLiteral("寻优已恢复"));
    }
}

void EnterCalcPage::onOptimizeStop()
{
    if (!m_optRunning) {
        m_statusBar->setText(QStringLiteral("当前没有进行中的寻优"));
        return;
    }
    m_optimizer->stop();
    m_statusBar->setText(QStringLiteral("正在停止寻优…"));
}

void EnterCalcPage::onOptimizeProgress(int percent)
{
    if (m_discardOptimizationResults) {
        return;
    }
    m_optProgressPercent = percent;
    if (m_runningOptSettings.enhancedCoverage) {
        m_statusBar->setText(QStringLiteral("增强覆盖阶段%1：总预算进度%2%（本阶段计划%3，总处理预算%4）；局部结束可能早于预算用完。")
            .arg(m_optStage).arg(percent).arg(m_optStagePlanned).arg(m_runningOptSettings.combinationBudget));
        return;
    }
    const QString phase = m_runningOptSettings.hasRefinement()
        ? (m_optStage > 1 ? QStringLiteral("细搜第%1/%2轮").arg(m_optStage - 1).arg(m_runningOptSettings.fineRoundCount())
                          : QStringLiteral("粗搜")) : QStringLiteral("单轮网格");
    m_statusBar->setText(QStringLiteral("%1进行中：%2%（本阶段计划%3组合）")
        .arg(phase).arg(percent).arg(m_optStagePlanned));
}

void EnterCalcPage::onOptimizeCandidate(const OptimizeCandidate &candidate)
{
    if (m_discardOptimizationResults) {
        return;
    }
    OptimizationResult scheme = candidate.scheme;
    scheme.schemeIdx = m_schemeTable->rowCount() + 1;   // 序号按入库顺序编排
    m_schemeTable->addResult(scheme);
    // 保存完整候选（input+result+方案行），供确认方案时取回
    OptimizeCandidate saved = candidate;
    saved.scheme = scheme;
    m_schemeData.insert(scheme.schemeIdx, saved);
    m_schemeParams.insert(scheme.schemeIdx, m_runningOptParams);
}

void EnterCalcPage::onOptimizeCandidates(const QVector<OptimizeCandidate> &candidates)
{
    if (m_discardOptimizationResults || !m_optRunning) return;
    const bool sorting = m_schemeTable->isSortingEnabled();
    m_schemeTable->setUpdatesEnabled(false);
    m_schemeTable->setSortingEnabled(false);
    m_schemeTable->clearResults();
    m_schemeData.clear();
    m_schemeParams.clear();
    m_confirmedSchemeIdx = -1;
    for (const auto &candidate : candidates) onOptimizeCandidate(candidate);
    m_schemeTable->setSortingEnabled(sorting);
    m_schemeTable->setUpdatesEnabled(true);
}

void EnterCalcPage::onOptimizeFinished(bool stopped, const OptimizeCandidate &best,
                                       const OptimizationRunSummary &summary)
{
    m_optRunning = false;
    if (m_discardOptimizationResults) {
        m_discardOptimizationResults = false;
        m_pauseBtn->setText(QStringLiteral("暂停计算"));
        m_statusBar->setText(QStringLiteral("旧参数寻优已停止，可按新参数重新运行"));
        return;
    }
    if (m_pauseBtn) {
        m_pauseBtn->setText(QStringLiteral("暂停计算"));
    }
    m_optSummary = summary;
    m_optSummaryAvailable = true;
    m_optStopped = stopped;
    m_optBestCost = summary.accepted > 0 ? optimizationMaterialCost(best.result) : 0.0;
    if (summary.accepted > 0) {
        // 最优（材料成本最低）方案加载到结果面板与打印/保存链路
        m_confirmedSchemeIdx = -1;
        m_lastInput = best.input;
        m_lastParams = m_runningOptParams;
        m_emResult = best.result;
        m_hasResult = true;
        m_emResultPanel->loadResult(m_emResult);
        updatePrintSheet(m_lastParams, best.input, best.result);
    }
    QString text = QStringLiteral("寻优%1：实际计算%2/%3组合，可行%4，计算失败%5，约束剔除%6。")
        .arg(stopped ? QStringLiteral("已停止") : QStringLiteral("完成"))
        .arg(summary.evaluated).arg(summary.planned).arg(summary.accepted)
        .arg(summary.invalid).arg(summary.constraintRejected);
    text += QStringLiteral("保留%1，未保留%2，工艺预检剔除%3。 ")
        .arg(summary.retained).arg(summary.omitted).arg(summary.craftRejected);
    if (summary.accepted > 0)
        text += QStringLiteral("已评估最优材料合计%1元。 ").arg(m_optBestCost, 0, 'f', 2);
    if (summary.wireFormRejected > 0)
        text += QStringLiteral("另有%1组合因扁线宽=厚预检剔除，未调用引擎。 ").arg(summary.wireFormRejected);
    if (!summary.error.isEmpty()) text += summary.error;
    if (!summary.skippedChecks.isEmpty()) text += QStringLiteral("部分指标未校核。 ");
    if (m_runningOptSettings.hasRefinement()) {
        text += QStringLiteral("粗搜/细搜引擎调用%1/%2，去重%3。 ")
            .arg(summary.coarse.evaluated).arg(summary.fine.evaluated).arg(summary.duplicateSkipped);
    }
    if (!summary.stopReason.isEmpty()) text += summary.stopReason + QLatin1Char(' ');
    text += QStringLiteral("详见「寻优统计」。");
    m_statusBar->setText(text);
}

void EnterCalcPage::showOptimizationSummary()
{
    if (m_optRunning || !m_optSummaryAvailable) {
        QMessageBox::information(this, QStringLiteral("寻优统计"),
            m_optRunning ? QStringLiteral("本轮寻优进行中，结束或停止后查看统计。")
                         : QStringLiteral("尚无本轮寻优统计，请先运行寻优。"));
        return;
    }
    const auto &s = m_optSummary;
    const bool twoStages = m_runningOptSettings.hasRefinement();
    const bool multiRound = m_runningOptSettings.method == OptimizationSettings::MultiRound;
    QString text = QStringLiteral("本轮：%1；%10，单后台计算线程。\n目标：已启用约束通过的候选中，本轮价格口径下材料合计最低。\n%2\n\n"
        "计划组合：%3\n实际引擎计算：%4\n全部可行候选：%5\n计算失败或成本无效：%6\n性能约束剔除：%7\n未评估：%8\n耗时：%9秒（含暂停）\n")
        .arg(m_optStopped ? QStringLiteral("已停止") : QStringLiteral("已结束"), CostBasisNotes::engine())
        .arg(s.planned).arg(s.evaluated).arg(s.accepted).arg(s.invalid)
        .arg(s.constraintRejected).arg(s.planned - s.processedCount()).arg(s.elapsed_ms / 1000.0, 0, 'f', 3)
        .arg(m_runningOptSettings.enhancedCoverage ? QStringLiteral("增强覆盖（%1，方向扩展%2）")
                 .arg(multiRound ? QStringLiteral("多轮细化") : (twoStages ? QStringLiteral("一轮细搜") : QStringLiteral("单轮网格")),
                      m_runningOptSettings.expandCoverage ? QStringLiteral("开启") : QStringLiteral("关闭"))
             : multiRound ? QStringLiteral("粗搜＋多轮细化")
                       : (twoStages ? QStringLiteral("粗搜＋一轮细搜") : QStringLiteral("单轮网格搜索")));
    text += QStringLiteral("总处理预算：%1；已消耗%2，剩余%3。\n保留展示：%4；未保留：%5（仅展示裁剪，不是计算失败）。\n企业工艺预检剔除：%6（未调用引擎）。\n%7\n")
        .arg(m_runningOptSettings.combinationBudget).arg(s.processedCount())
        .arg(qMax(0, m_runningOptSettings.combinationBudget - s.processedCount()))
        .arg(s.retained).arg(s.omitted).arg(s.craftRejected)
        .arg(m_runningOptSettings.craftConstraints.description());
    if (m_runningOptSettings.enhancedCoverage) {
        const auto phaseText = [](const QString &name, const OptimizationStageSummary &stage) {
            return QStringLiteral("%1：计划%2，处理%3，引擎%4，可行%5，失败%6，性能剔除%7，线型预检%8，工艺预检%9，未处理%10，耗时%11秒。\n")
                .arg(name).arg(stage.planned).arg(stage.processedCount()).arg(stage.evaluated)
                .arg(stage.accepted).arg(stage.invalid).arg(stage.constraintRejected)
                .arg(stage.wireFormRejected).arg(stage.craftRejected)
                .arg(stage.planned - stage.processedCount()).arg(stage.elapsed_ms / 1000.0, 0, 'f', 3);
        };
        text += QStringLiteral("\n增强覆盖分阶段（真实计划与处理量；未生成阶段不计入计划）：\n") + phaseText(QStringLiteral("初始粗搜"), s.coarse);
        const auto appendStages = [&](const QVector<OptimizationRefinementSummary> &stages, const QString &fallback) {
            for (const auto &stage : stages) {
                text += phaseText(stage.phaseLabel.isEmpty() ? fallback + QString::number(stage.round) : stage.phaseLabel, stage);
                text += QStringLiteral("  中心%1，提议%2，重复%3，%4；最低成本%5 → %6元，改善%7%。\n")
                    .arg(stage.seedCount).arg(stage.generated).arg(stage.duplicateSkipped)
                    .arg(stage.completed ? QStringLiteral("已完成") : QStringLiteral("未完成或无新增点"))
                    .arg(stage.bestCostBefore, 0, 'f', 2).arg(stage.bestCostAfter, 0, 'f', 2)
                    .arg(stage.improvement_pct, 0, 'f', 6);
            }
        };
        appendStages(s.refinements, QStringLiteral("局部细化"));
        appendStages(s.expansions, QStringLiteral("方向扩展"));
        text += QStringLiteral("停止原因：%1\n中心与区域覆盖：\n%2\n初始／实际探索／用户硬边界：\n%3\n")
            .arg(s.stopReason, s.centerDetails.join(QLatin1Char('\n')), s.coverageDetails.join(QLatin1Char('\n')));
        text += QStringLiteral("报告中极值仅表示已处理点的包围范围，不等于其中全部网格已穷举。局部细化和资源裁剪不证明全局最优。\n");
    } else if (twoStages) {
        const auto phaseText = [](const QString &name, const OptimizationStageSummary &stage) {
            return QStringLiteral("%1：计划%2，已处理%3，引擎调用%4，可行%5，失败%6，约束剔除%7，线型预检%8，未处理%9，耗时%10秒，工艺预检%11。\n")
                .arg(name).arg(stage.planned).arg(stage.processedCount()).arg(stage.evaluated)
                .arg(stage.accepted).arg(stage.invalid).arg(stage.constraintRejected).arg(stage.wireFormRejected)
                .arg(stage.planned - stage.processedCount()).arg(stage.elapsed_ms / 1000.0, 0, 'f', 3).arg(stage.craftRejected);
        };
        text += QStringLiteral("\n分轮统计（总量=粗搜+全部细搜轮的对应数量）：\n")
            + phaseText(QStringLiteral("粗搜"), s.coarse);
        int completedRounds = 0;
        for (const auto &round : s.refinements) {
            if (round.completed) ++completedRounds;
            text += phaseText(QStringLiteral("细搜第%1轮%2").arg(round.round)
                .arg(round.planned == 0 ? QStringLiteral("（无新增组合）")
                                      : (round.completed ? QStringLiteral("（已完成）") : QStringLiteral("（未完成）"))), round);
            text += QStringLiteral("  中心%1个，提议%2，重复跳过%3；连续尺寸为原步长的1/%4。\n"
                "  轮前最低%5元 → 轮后已评估最低%6元；改善%7元（%8%）%9。\n")
                .arg(round.seedCount).arg(round.generated).arg(round.duplicateSkipped).arg(1 << round.round)
                .arg(round.bestCostBefore, 0, 'f', 2).arg(round.bestCostAfter, 0, 'f', 2)
                .arg(round.bestCostBefore - round.bestCostAfter, 0, 'f', 2).arg(round.improvement_pct, 0, 'f', 6)
                .arg(round.completed ? QString() : QStringLiteral("；不用于低改善判定"));
        }
        text += phaseText(QStringLiteral("全部细搜合计（不是额外一轮）"), s.fine);
        text += QStringLiteral("最大细搜轮数%1；完整完成%2轮；保守总预算≤%3。\n")
            .arg(m_runningOptSettings.fineRoundCount()).arg(completedRounds).arg(m_runningOptSettings.runUpperBound());
        if (multiRound) text += QStringLiteral("停止判定：连续2个完整细搜轮的未舍入成本改善均<0.01%，或无新增组合；整数/圆线始终1档。\n");
        text += QStringLiteral("各轮中心次数累计%1；邻域原始提议合计%2，重复跳过%3，唯一新增计划%4。\n"
            "重复提议不调用引擎、不重复入库、不计入计算失败。\n")
            .arg(s.fineSeedCount).arg(s.fineGenerated).arg(s.duplicateSkipped).arg(s.fine.planned);
        if (!s.stopReason.isEmpty()) text += QStringLiteral("停止原因：") + s.stopReason + QLatin1Char('\n');
        if (s.coarseHasBest) {
            const double saving = s.coarseBestCost - m_optBestCost;
            text += QStringLiteral("粗搜已评估最低成本%1元；最终已评估最低成本%2元；改善%3元（%4%）。\n")
                .arg(s.coarseBestCost, 0, 'f', 2).arg(m_optBestCost, 0, 'f', 2).arg(saving, 0, 'f', 2)
                .arg(s.coarseBestCost > 0.0 ? saving * 100.0 / s.coarseBestCost : 0.0, 0, 'f', 3);
        }
        text += QStringLiteral("连续尺寸逐轮减半，中心左右各1档；整数及圆线保持1档，原边界和固定量不变。\n"
            "本批为有停止条件的局部细化，不保证严格改善、不代表全局最优；人工停止时仅报告已处理范围，未生成轮次不计入计划。\n\n");
    }
    text += QStringLiteral("尺寸预检剔除（扁线宽=厚，未调用引擎）：%1\n已处理组合：%2\n"
                           "已处理=实际引擎计算+尺寸预检剔除+工艺预检剔除；计划=已处理+未评估。\n")
        .arg(s.wireFormRejected).arg(s.processedCount());
    if (!s.error.isEmpty()) text += QStringLiteral("启动错误：") + s.error + QLatin1Char('\n');
    if (s.accepted > 0)
        text += QStringLiteral("已评估候选最低材料合计：%1元%2\n")
            .arg(m_optBestCost, 0, 'f', 2)
            .arg(m_optStopped ? QStringLiteral("（仅本次已算范围，不代表全部网格最优）") : QString());
    else text += QStringLiteral("无入库候选，本轮没有最优方案。\n");
    text += QStringLiteral("\n最低成本可行方案性能裕量（本轮冻结标准及允许偏差）：\n");
    if (!s.hasBest) {
        text += QStringLiteral("没有已评估可行方案，不报告性能裕量；不能用0值或失败候选代替。\n");
    } else {
        text += s.bestPerformanceMargins.join(QLatin1Char('\n')) + QLatin1Char('\n');
    }
    text += QStringLiteral("上限裕量=允许上限－实际值；区间余量分别为实际值－下限、上限－实际值。\n"
        "限值沿用本轮实际筛选公式（已含允许偏差）；正值表示有余量、0表示贴限、负值表示越限，不截断或按显示舍入判定。\n"
        "仅供该候选对照已启用指标，不是制造安全保证或综合安全评分，也不改变成本选优。人工停止/提前结束仅报告已评估候选。\n");
    text += QStringLiteral("\n最低成本可行方案触边提示（相对初始冻结范围；增强探索极值另列）：\n");
    if (!s.hasBest) {
        text += QStringLiteral("没有已评估可行方案，不判断触边；不能记为未触边。\n");
    } else if (s.boundarySearchDimensions == 0) {
        text += QStringLiteral("无可判断的尺寸/规格搜索方向：尺寸固定或范围为0，圆线固定或只有1档；不判断触边。\n");
    } else if (s.bestBoundaryHits.isEmpty()) {
        text += QStringLiteral("当前最低成本可行方案未达到参与搜索的尺寸/规格端点；不代表全局最优。\n");
    } else {
        text += s.bestBoundaryHits.join(QLatin1Char('\n')) + QLatin1Char('\n');
        text += m_runningOptSettings.enhancedCoverage && m_runningOptSettings.expandCoverage
            ? QStringLiteral("仅在用户已填写的硬边界内受控扩展，见扩展阶段与探索范围；触边不说明范围外一定更优，不放宽性能约束。\n")
            : QStringLiteral("可人工核对是否需要扩大范围；触边不说明范围外一定更优。本轮未授权自动扩展，不放宽性能约束。\n");
    }
    text += QStringLiteral("仅针对本轮已评估可行方案中的最低材料成本候选；同成本取遍历中先遇到的方案，不汇总全部并列方案。\n"
        "人工停止或提前结束时未评估区域不作推断；固定项和零范围不计触边，硅钢牌号是分类变量、不判断上下限。\n");
    text += QStringLiteral("\n硅钢牌号：%1\n")
        .arg(m_runningOptSettings.searchSteelGrade
            ? QStringLiteral("联合寻优，冻结参与清单：") + m_runningOptSettings.steelGrades.join(QStringLiteral("、"))
            : QStringLiteral("固定基准：") + m_runningOptInput.steelGrade);
    if (m_runningOptSettings.steelPricing == OptimizationSettings::CustomSteelPrices) {
        text += QStringLiteral("冻结硅钢价格：按牌号自定义，报价页独立。\n");
        const QStringList grades = m_runningOptSettings.searchSteelGrade
            ? m_runningOptSettings.steelGrades : QStringList{m_runningOptInput.steelGrade};
        for (const auto &grade : grades)
            text += QStringLiteral("  %1：%2元/kg\n").arg(grade)
                .arg(m_runningOptSettings.steelGradePrices.value(CalcInput::canonicalSteelGrade(grade)), 0, 'g', 15);
    } else {
        text += QStringLiteral("默认硅钢价：已对应牌号按所选厂家取价。宝武首缺系数时采用民营价，原有牌号沿用原内置17元/kg。\n");
    }
    text += m_runningOptSettings.materialPrices.description() + QLatin1Char('\n');
    text += QStringLiteral("仅本轮价格口径下比较，不等于实际采购全成本最优。\n");
    if (m_runningOptSettings.searchSteelGrade && twoStages && !m_runningOptSettings.enhancedCoverage)
        text += QStringLiteral("粗搜计划覆盖全部勾选牌号，实际处理量见下表；细搜按全体可行方案最低成本3中心，仅保持中心牌号，不保证各牌号都有细搜中心。\n");
    text += QStringLiteral("按牌号统计（粗搜、细搜及扩展的唯一新增计划/实际处理量，暂停或提前停止不补算）：\n");
    for (auto it = s.steelSummaries.cbegin(); it != s.steelSummaries.cend(); ++it) {
        const auto &grade = it.value();
        text += QStringLiteral("%1（片厚%2 mm）：计划%3，已处理%4，引擎调用%5，可行%6，失败%7，约束剔除%8，线型预检%9，未处理%10，工艺预检%11。\n")
            .arg(it.key()).arg(CalcInput::thicknessFromSteelGrade(it.key())).arg(grade.planned)
            .arg(grade.processedCount()).arg(grade.evaluated).arg(grade.accepted).arg(grade.invalid)
            .arg(grade.constraintRejected).arg(grade.wireFormRejected).arg(grade.planned - grade.processedCount()).arg(grade.craftRejected);
        text += grade.hasBest
            ? QStringLiteral("  已评估可行候选最低材料合计：%1元。\n").arg(grade.bestCost, 0, 'f', 2)
            : QStringLiteral("  无已评估可行候选，不报告最低成本。\n");
    }
    text += QStringLiteral("牌号各项数量相加应等于本次总量；未处理或不合格牌号不能当作零成本方案。\n");
    text += QStringLiteral("\n冻结订单：%1\n容量%2 kVA；高压%3 kV；低压%4 kV；联结组别%5\n")
        .arg(m_runningOptParams.productModel).arg(m_runningOptInput.capacity_kVA)
        .arg(m_runningOptInput.hvRated_kV).arg(m_runningOptInput.lvRated_kV)
        .arg(m_runningOptParams.connectionGroup);
    const auto &p = m_runningOptParams;
    text += QStringLiteral("冻结标准：%1\n空载损耗%2 W，最大偏差%3%；负载损耗%4 W，最大偏差%5%；\n"
        "总损耗%6 W，最大偏差%7%；空载电流%8%，最大偏差%9%；\n")
        .arg(p.standardMode == TransformerParams::StandardMode::BuiltIn ? QStringLiteral("内置") : QStringLiteral("自定义"))
        .arg(p.noLoadLossStd_W).arg(p.noLoadLossMaxDev_pct).arg(p.loadLossStd_W)
        .arg(p.loadLossMaxDev_pct).arg(p.totalLossStd_W).arg(p.totalLossMaxDev_pct)
        .arg(p.noLoadCurrentStd_pct).arg(p.noLoadCurrentMaxDev_pct);
    text += QStringLiteral("阻抗电压%1%，允许偏差[%2%，%3%]；\n油顶层温升%4 K；高压绕组温升%5 K；低压绕组温升%6 K。\n")
        .arg(p.impedanceVoltageStd_pct).arg(p.impedanceVoltageMinDev_pct).arg(p.impedanceVoltageMaxDev_pct)
        .arg(p.oilTopTempRise_K).arg(p.hvCoilTempRise_K).arg(p.lvCoilTempRise_K);
    text += QStringLiteral("\n搜索边界（基准 ± 步数×步长）：\n");
    const auto &settings = m_runningOptSettings;
    const double bases[] = {m_runningOptInput.coreDiameter_mm, m_runningOptInput.coreStraight_mm,
                           double(m_runningOptInput.lvTurns), double(m_runningOptInput.hvTurnsPerLayer),
                           m_runningOptInput.lvFoilThick_mm, m_runningOptInput.lvFoilWidth_mm,
                           m_runningOptInput.hvBareWidth_mm, m_runningOptInput.hvBareThick_mm,
                           m_runningOptInput.mainDuctWidth_mm};
    const int ranges[] = {settings.diameterRadius(), settings.straightRadius(), settings.lvTurnsRadius(), settings.hvLayersRadius(),
                          settings.lvFoilThickRadius(), settings.lvFoilWidthRadius(), settings.hvBareWidthRadius(), settings.hvBareThickRadius(),
                          settings.searchMainDuct ? settings.mainDuctRange : 0};
    const double steps[] = {settings.searchDiameter ? settings.diaStep_mm : 0.0,
                           settings.searchStraight ? settings.straightStep_mm : 0.0, 1.0, 1.0,
                           settings.searchLvFoilThick ? settings.lvFoilThickStep_mm : 0.0,
                           settings.searchLvFoilWidth ? settings.lvFoilWidthStep_mm : 0.0,
                           settings.searchHvBareWidth ? settings.hvBareWidthStep_mm : 0.0,
                           settings.searchHvBareThick ? settings.hvBareThickStep_mm : 0.0,
                           settings.searchMainDuct ? settings.mainDuctStep_mm : 0.0};
    const bool enabled[] = {settings.searchDiameter, settings.searchStraight, settings.searchLvTurns, settings.searchHvLayers,
                           settings.searchLvFoilThick, settings.searchLvFoilWidth, settings.searchHvBareWidth, settings.searchHvBareThick,
                           settings.searchMainDuct};
    const QStringList names = {QStringLiteral("铁芯直径mm"), QStringLiteral("直线段长mm"),
                              QStringLiteral("低压匝数"), QStringLiteral("高压总层数W12"),
                              QStringLiteral("低压箔厚mm"), QStringLiteral("低压箔宽mm"),
                              QStringLiteral("高压裸线宽mm"), QStringLiteral("高压裸线厚mm"), QStringLiteral("主油道宽mm")};
    for (int i = 0; i < 9; ++i) {
        if ((i == 6 || i == 7) && settings.searchHvRoundWire) {
            text += names[i] + QStringLiteral("：不独立搜索，由圆线表内直径同步。\n");
            continue;
        }
        text += QStringLiteral("%1：%2 ～ %3；%4；步长%5，±%6步\n").arg(names[i])
            .arg(bases[i] - ranges[i] * steps[i]).arg(bases[i] + ranges[i] * steps[i])
            .arg(enabled[i] ? QStringLiteral("参与") : QStringLiteral("固定")).arg(steps[i]).arg(ranges[i]);
        if (twoStages && !settings.enhancedCoverage && ranges[i] > 0 && i != 2 && i != 3) {
            for (const auto &round : s.refinements)
                text += QStringLiteral("  第%1轮细搜步长：%2 mm（仍裁剪到上述边界）\n")
                    .arg(round.round).arg(std::ldexp(steps[i], -round.round), 0, 'g', 12);
        }
    }
    if (settings.searchHvRoundWire) {
        QStringList diameters;
        for (double diameter : settings.hvRoundWireDiameters)
            diameters << PerformanceCriteria::valueText(diameter);
        text += QStringLiteral("圆线表内相邻±%1档；实际%2档，冻结参与直径(mm)：%3\n表端只取已有档，不插值、不越界；宽厚同步。\n")
            .arg(settings.hvRoundWireRange).arg(diameters.size()).arg(diameters.join(QStringLiteral("、")));
    } else {
        text += QStringLiteral("圆线规格：固定／不参与。\n");
    }
    text += QStringLiteral("低压箔尺寸及高压扁线宽/厚为设计尺寸搜索，非库存选型；制造规格仍需核对。\n");
    text += QStringLiteral("冻结高压线型：%1；绝缘：%2。扁线宽=厚的组合预检剔除，不切换圆线。\n")
        .arg(m_runningOptInput.isRoundHighVoltageWire() ? QStringLiteral("圆线（表内规格）") : QStringLiteral("扁线"),
             m_runningOptInput.resolvedInsulationType());
    text += QStringLiteral("\n未校核指标（标准值≤0）：")
        + (s.skippedChecks.isEmpty() ? QStringLiteral("无") : s.skippedChecks.join(QStringLiteral("、")))
        + QStringLiteral("\n这里只检查引擎现有损耗、空载电流、阻抗、温升指标，不等于所有制造与试验校核。\n\n淘汰原因次数（同一组合可违反多项，不能相加作为剔除组合数）：\n");
    for (auto it = s.rejectionReasons.cbegin(); it != s.rejectionReasons.cend(); ++it)
        text += QStringLiteral("%1：%2\n").arg(it.key()).arg(it.value());
    if (s.rejectionReasons.isEmpty()) text += QStringLiteral("无\n");
    if (!s.calculationErrors.isEmpty()) {
        text += QStringLiteral("\n引擎失败详情（最多20种，其余合并）：\n");
        for (auto it = s.calculationErrors.cbegin(); it != s.calculationErrors.cend(); ++it)
            text += QStringLiteral("%1：%2\n").arg(it.key()).arg(it.value());
    }
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("寻优统计 - 本轮冻结输入与实际评估"));
    dlg.resize(780, 640);
    QVBoxLayout layout(&dlg);
    auto *report = new QPlainTextEdit(&dlg);
    report->setReadOnly(true);
    report->setPlainText(text);
    layout.addWidget(report);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    auto *exportReport = buttons->addButton(QStringLiteral("导出报告…"), QDialogButtonBox::ActionRole);
    exportReport->setToolTip(QStringLiteral("保存当前显示的本轮统计为UTF-8文本，仅供留档，不能恢复或重放计算。"));
    connect(exportReport, &QPushButton::clicked, &dlg, [this, &dlg, text]() {
        QFileDialog fileDialog(&dlg, QStringLiteral("导出本轮寻优报告"));
        fileDialog.setAcceptMode(QFileDialog::AcceptSave);
        fileDialog.setFileMode(QFileDialog::AnyFile);
        fileDialog.setNameFilter(QStringLiteral("文本报告 (*.txt)"));
        fileDialog.setDefaultSuffix(QStringLiteral("txt"));
        fileDialog.selectFile(QStringLiteral("寻优报告_%1.txt")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))));
        if (fileDialog.exec() != QDialog::Accepted) return;
        const QString path = fileDialog.selectedFiles().value(0);
        if (path.isEmpty()) return;
        // 原子写入：失败时不损坏已存在的报告，不退回直接截断写入。
        QSaveFile file(path);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly)) {
            QMessageBox::warning(&dlg, QStringLiteral("报告保存失败"),
                QStringLiteral("无法保存到%1：\n%2").arg(path, file.errorString()));
            return;
        }
        const QByteArray data = text.toUtf8();
        if (file.write(data) != data.size()) {
            const QString error = file.errorString();
            file.cancelWriting();
            QMessageBox::warning(&dlg, QStringLiteral("报告保存失败"),
                QStringLiteral("报告写入不完整：%1\n%2").arg(path, error));
            return;
        }
        if (!file.commit()) {
            QMessageBox::warning(&dlg, QStringLiteral("报告保存失败"),
                QStringLiteral("无法完成报告保存：%1\n%2").arg(path, file.errorString()));
            return;
        }
        m_statusBar->setText(QStringLiteral("本轮寻优报告已导出（UTF-8文本）：%1").arg(path));
        QMessageBox::information(&dlg, QStringLiteral("报告已保存"),
            QStringLiteral("已保存当前显示的统计：\n%1\n此文件仅供留档，不能恢复或重放计算。").arg(path));
    });
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout.addWidget(buttons);
    dlg.exec();
}

void EnterCalcPage::onSelfTest()
{
    const QString report = ElectromagneticEngine::selfTestReport();
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("对拍自检（SB20-M-630-10 计算单缓存值）"));
    box.setText(report);
    box.setTextFormat(Qt::PlainText);
    box.setIcon(QMessageBox::Information);
    box.setFont(QFont(QStringLiteral("Consolas")));
    box.exec();
    m_statusBar->setText(QStringLiteral("对拍自检已执行，详见弹窗报告"));
}

void EnterCalcPage::onCandidateComparison()
{
    if(m_optRunning){QMessageBox::information(this,QStringLiteral("寻优进行中"),QStringLiteral("请先结束或停止本轮寻优，再对已保留方案做DNN旁路对比。"));return;}
    QVector<OptimizeCandidate> visible;
    for(int row=0;row<m_schemeTable->rowCount();++row){
        if(m_schemeTable->isRowHidden(row))continue;
        bool ok=false;const int id=m_schemeTable->item(row,1)?m_schemeTable->item(row,1)->text().toInt(&ok):-1;
        if(!ok||!m_schemeData.contains(id)){QMessageBox::warning(this,QStringLiteral("方案快照不完整"),QStringLiteral("可见方案缺少完整原始结果，本次未进行对比。请重新计算或载入方案。"));return;}
        visible.append(m_schemeData.value(id));
    }
    if(visible.isEmpty()){QMessageBox::information(this,QStringLiteral("暂无可见方案"),QStringLiteral("请先计算或寻优，并在方案选择中显示需要比较的方案。"));return;}
    CandidateComparisonDialog dialog(visible,QFileInfo(SelfLearning::datasetPath()).absolutePath(),this);
    dialog.exec(); // Read-only snapshot: deliberately no writeback to any formal data.
}

void EnterCalcPage::onSaveCalcSheet()
{
    if (!m_hasResult) {
        // 未计算过时先执行一次默认输入的全链路计算
        onRunEmCalc();
        if (!m_hasResult) {
            return;
        }
    }
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("保存计算单"),
        QStringLiteral("SB20-M-630-10计算单.txt"),
        QStringLiteral("文本文件 (*.txt)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("保存计算单"),
                             QStringLiteral("无法写入文件: %1").arg(path));
        return;
    }
    QTextStream ts(&file);
    ts.setEncoding(QStringConverter::Utf8);
    ts << EmResultPanel::resultText(m_emResult) << "\n";
    file.close();
    m_statusBar->setText(QStringLiteral("计算单已保存: %1").arg(path));
}

namespace {

// 表格分页绘制到打印机（表头每页重复，列宽按打印区宽度等比）；
// 按页面物理尺寸设置打印字号（HighResolution 打印机 DPI 远高于屏幕，
// 直接用屏幕字号会导致表格在纸面上只占一角）
} // namespace

// ---- 方案选择 Tab ----

void EnterCalcPage::onSortSchemes(bool ascending)
{
    if (m_schemeTable->rowCount() == 0) {
        m_statusBar->setText(QStringLiteral("暂无方案可排序，请先执行计算"));
        return;
    }
    m_schemeTable->sortItems(m_sortCol, ascending ? Qt::AscendingOrder : Qt::DescendingOrder);
    const auto *head = m_schemeTable->horizontalHeaderItem(m_sortCol);
    m_statusBar->setText(QStringLiteral("方案已按%1%2排序")
                             .arg(head ? head->text().replace(QLatin1Char('\n'), QLatin1Char(' '))
                                       : QString())
                             .arg(ascending ? QStringLiteral("升序") : QStringLiteral("降序")));
}

void EnterCalcPage::onSortCancel()
{
    if (m_schemeTable->rowCount() == 0) {
        m_statusBar->setText(QStringLiteral("暂无方案，无需取消排序"));
        return;
    }
    // 按方案序号列恢复原始顺序
    m_schemeTable->sortItems(1, Qt::AscendingOrder);
    m_statusBar->setText(QStringLiteral("已取消排序，恢复方案序号顺序"));
}

void EnterCalcPage::onFilterSchemes()
{
    if (m_schemeTable->rowCount() == 0) {
        m_statusBar->setText(QStringLiteral("暂无方案可筛选，请先执行计算"));
        return;
    }
    bool ok = false;
    const double limit = QInputDialog::getDouble(
        this, QStringLiteral("筛选方案"),
        QStringLiteral("本方案材料合计上限（元，取消则清除筛选）："),
        0.0, 0.0, 1e9, 1, &ok);
    int shown = 0;
    for (int r = 0; r < m_schemeTable->rowCount(); ++r) {
        const bool visible = ok
            && m_schemeTable->item(r, 2)
            && m_schemeTable->item(r, 2)->text().toDouble() <= limit;
        m_schemeTable->setRowHidden(r, ok ? !visible : false);
        if (!m_schemeTable->isRowHidden(r)) {
            ++shown;
        }
    }
    m_statusBar->setText(ok
        ? QStringLiteral("筛选：本方案材料合计 ≤ %1，共 %2/%3 个方案")
              .arg(QString::number(limit, 'f', 1)).arg(shown)
              .arg(m_schemeTable->rowCount())
        : QStringLiteral("已清除方案筛选"));
}

void EnterCalcPage::onSchemeColumnMenu()
{
    QMenu menu(this);
    for (int c = 1; c < m_schemeTable->columnCount(); ++c) {
        const auto *head = m_schemeTable->horizontalHeaderItem(c);
        if (!head) {
            continue;
        }
        auto *act = menu.addAction(head->text().replace(QLatin1Char('\n'), QLatin1Char(' ')));
        act->setCheckable(true);
        act->setChecked(!m_schemeTable->isColumnHidden(c));
        connect(act, &QAction::toggled, this, [this, c](bool on) {
            m_schemeTable->setColumnHidden(c, !on);
        });
    }
    menu.exec(QCursor::pos());
    m_statusBar->setText(QStringLiteral("显示选项已更新"));
}

void EnterCalcPage::onConfirmScheme()
{
    // 优先确认行内「选择」按钮标记的方案；无标记时退回当前选中行
    int row = m_schemeTable->markedRow();
    if (row < 0) {
        row = m_schemeTable->currentRow();
    }
    if (row < 0 || m_schemeTable->rowCount() == 0) {
        QMessageBox::information(this, QStringLiteral("方案确认"),
                                 QStringLiteral("请先在方案表中点击行内\"选择\"按钮标记一个方案"));
        return;
    }
    confirmSchemeAt(row);
}

void EnterCalcPage::onSchemeSelected(int row)
{
    if (m_optRunning) {
        QMessageBox::information(this, QStringLiteral("寻优进行中"),
            QStringLiteral("请先结束或停止本轮寻优，再打开方案修改弹窗。"));
        return;
    }
    if (row < 0 || row >= m_schemeTable->rowCount()) {
        return;
    }
    const int schemeIdx = m_schemeTable->item(row, 1)
                              ? m_schemeTable->item(row, 1)->text().toInt() : -1;
    const auto it = m_schemeData.constFind(schemeIdx);
    if (schemeIdx < 0 || it == m_schemeData.constEnd()) {
        return;
    }

    const auto params = ParamTableWidget::paramsForInput(
        m_schemeParams.value(schemeIdx, m_params), it->input);
    editCalculationSheet(it.value(), params, m_config, row, this);
}

bool EnterCalcPage::openDirectCalculation(const CalcInput &input, const StructureConfig &config, QWidget *parent)
{
    if (m_optRunning) {
        QMessageBox::information(parent, QStringLiteral("寻优进行中"),
            QStringLiteral("请先结束或停止本轮寻优，再打开直接计算。"));
        return false;
    }
    OptimizeCandidate original;
    original.input = input;
    return editCalculationSheet(original, ParamTableWidget::paramsForInput(input.performanceCriteria, input),
                                config, -1, parent);
}

bool EnterCalcPage::editCalculationSheet(OptimizeCandidate original, const TransformerParams &originalParams,
                                        const StructureConfig &config, int row, QWidget *parent)
{
    const bool direct = row < 0;
    const int schemeIdx = original.scheme.schemeIdx;
    const bool needsBarDefaults = original.input.lvConnectionBarThicknessText.trimmed().isEmpty()
        && original.input.lvConnectionBarWidthText.trimmed().isEmpty();
    if (needsBarDefaults) {
        original.input.lvConnectionBarThicknessText = QStringLiteral("6");
        original.input.lvConnectionBarWidthText = QStringLiteral("50");
    }
    CalculationSheetDialog dlg(parent);
    dlg.setWindowTitle(direct ? QStringLiteral("直接计算")
                              : QStringLiteral("方案计算单 - 方案 %1").arg(schemeIdx));
    dlg.setModal(true);
    dlg.setWindowFlags(dlg.windowFlags() | Qt::WindowMinMaxButtonsHint);
    const QSize available = dlg.screen()->availableGeometry().size();
    dlg.resize(qMin(1400, qMax(640, available.width() - 80)),
               qMin(860, qMax(480, available.height() - 100)));
    auto *layout = new QVBoxLayout(&dlg);
    layout->setContentsMargins(12, 12, 12, 12);

    const bool proMode = config.calcMode == StructureConfig::Professional;
    auto *sheet = new SchemeCalculationSheet(originalParams, config, original.input,
                                             original.result, proMode, &dlg);
    if (direct) sheet->setSupplementParametersVisible(false);
    auto *table = sheet->inputTable();
    layout->addWidget(sheet, 1);

    // 工作副本：弹窗内的编辑与重算不直接写回，确认时统一提交
    CalcInput working = original.input;
    CalcResult pendingResult = original.result;
    TransformerParams pendingParams = originalParams;

    // 结果摘要（计算/确认后刷新）
    const auto summaryText = [](const CalcResult &r, const TransformerParams &params) {
        if (!r.valid) {
            return QStringLiteral("尚未计算，修改参数后自动更新");
        }
        QString text = QStringLiteral(
                   "本方案材料合计 %1 元 | 空载损耗 %2 W | 负载损耗 %3 W | 阻抗电压 %4 % "
                   "| 油顶层温升 %5 K")
            .arg(QString::number(r.cost.materialCost, 'f', 0),
                 QString::number(r.core.noLoadLoss_W, 'f', 1),
                 QString::number(r.winding.loadLoss_W, 'f', 1),
                 QString::number(r.impedance.impedance_pct, 'f', 2),
                 QString::number(r.thermal.oilTopRise_K, 'f', 1));
        const auto checks = checkSchemeConstraints(params, r);
        text += checks.passed ? QStringLiteral("\n已启用指标通过")
                              : QStringLiteral("\n注意：") + checks.violations.join(QStringLiteral("；"));
        if (!checks.skippedChecks.isEmpty())
            text += QStringLiteral("；未校核：") + checks.skippedChecks.join(QStringLiteral("、"));
        return text;
    };
    auto *summary = new QLabel(summaryText(pendingResult, originalParams), &dlg);
    summary->setObjectName(QStringLiteral("schemeCalculationSummary"));
    summary->setWordWrap(true);
    summary->setStyleSheet("color: #607368; font-size: 12px;");
    layout->addWidget(summary);

    QTimer autoCalcTimer(&dlg);
    autoCalcTimer.setSingleShot(true);
    autoCalcTimer.setInterval(150); // 合并同一次编辑触发的多个联动，不要求额外点击。
    bool recalculating = false;
    // 自动预览无模态警告；确认仍执行完整校验及原人工核对规则。
    const auto recalc = [&](bool interactive) -> bool {
        autoCalcTimer.stop();
        const QScopedValueRollback<bool> guard(recalculating, true);
        sheet->markPending();
        CalcInput in = working;
        TransformerParams params;
        QString inputError;
        const bool collected = sheet->captureCoilForm(in, inputError)
            && sheet->inputsReady(inputError)
            && table->collectForCalculation(params, in, inputError, interactive);
        sheet->refreshInputValues(); // 完整型号提交时的屏蔽信号联动也要回显，失败时同样同步。
        if (!collected) {
            sheet->showCalculationError(inputError);
            summary->setText(sheet->partialPreviewStatus().isEmpty()
                ? QStringLiteral("当前参数未完成有效计算：") + inputError
                : QStringLiteral("本次仅更新部分联动；整机校核待完成，未确认或保存方案。"));
            if (interactive) QMessageBox::warning(&dlg, QStringLiteral("方案输入不可用"), inputError);
            return false;
        }
        CalcResult res;
        sheet->captureManualTrims(in);
        if (!m_engine.calcElectromagnetic(in, res, true) || !res.valid) {
            sheet->showCalculationError(res.error);
            summary->setText(QStringLiteral("当前参数计算失败：") + res.error);
            if (interactive) QMessageBox::warning(&dlg, QStringLiteral("方案计算"), QStringLiteral("计算失败: %1").arg(res.error));
            return false;
        }
        working = in;
        pendingResult = res;
        pendingParams = params;
        sheet->refreshResult(pendingResult);
        summary->setText(summaryText(pendingResult, pendingParams));
        return true;
    };

    auto *btnRow = new QHBoxLayout;
    auto *okBtn = new QPushButton(QStringLiteral("确认方案"), &dlg);
    okBtn->setObjectName(QStringLiteral("confirmSchemeButton"));
    auto *saveBtn = new QPushButton(QStringLiteral("保存方案库"), &dlg);
    saveBtn->setObjectName(QStringLiteral("saveSchemeLibraryButton"));
    saveBtn->setAutoDefault(false);
    auto *excelBtn = new QPushButton(QStringLiteral("输出Excel"), &dlg);
    excelBtn->setObjectName(QStringLiteral("exportLinkedExcelButton"));
    excelBtn->setAutoDefault(false);
    auto *cancelBtn = new QPushButton(QStringLiteral("取消"), &dlg);
    okBtn->setAutoDefault(false);
    cancelBtn->setAutoDefault(false); // 在型号或单元格内按回车不意外提交方案。
    okBtn->setCursor(Qt::PointingHandCursor);
    cancelBtn->setCursor(Qt::PointingHandCursor);
    okBtn->setStyleSheet(
        "QPushButton { background: #217346; color: #ffffff; font-size: 12px;"
        " padding: 5px 18px; border: none; border-radius: 4px; font-weight: bold; }"
        "QPushButton:hover { background: #217346; }");
    cancelBtn->setStyleSheet(
        "QPushButton { background: rgba(255,255,255,0.08); color: #607368;"
        " font-size: 12px; padding: 5px 18px; border: 1px solid #D3DDD6;"
        " border-radius: 4px; }"
        "QPushButton:hover { background: rgba(255,255,255,0.15); }");
    btnRow->addStretch(1);
    btnRow->addWidget(excelBtn);
    btnRow->addWidget(saveBtn);
    btnRow->addWidget(okBtn);
    btnRow->addWidget(cancelBtn);
    layout->addLayout(btnRow);

    connect(sheet, &SchemeCalculationSheet::inputEdited, &dlg, [&]() {
        if (!recalculating) autoCalcTimer.start();
    });
    connect(&autoCalcTimer, &QTimer::timeout, &dlg, [&]() { recalc(false); });

    connect(okBtn, &QPushButton::clicked, &dlg, [&]() {
        // 子控件未必发出 itemChanged，确认时收集、校验并重算。
        if (recalc(true)) dlg.accept();
    });

    connect(excelBtn, &QPushButton::clicked, &dlg, [&]() {
        if(!recalc(true))return;
        const QString path=QFileDialog::getSaveFileName(&dlg,QStringLiteral("输出联动计算单Excel"),
            direct ? QStringLiteral("直接计算_计算单.xlsx") : QStringLiteral("方案%1_计算单.xlsx").arg(schemeIdx),
            QStringLiteral("Excel工作簿 (*.xlsx)"));
        if(path.isEmpty())return;
        QString error;
        if(!sheet->exportExcel(path,working,pendingParams,pendingResult,error))
            QMessageBox::warning(&dlg,QStringLiteral("Excel导出失败"),error);
        else QMessageBox::information(&dlg,QStringLiteral("Excel导出完成"),
            QStringLiteral("已导出原计算单格式、下拉控件与联动公式。请用桌面Excel打开并自动重算，程序结果见“导出说明”表供复核。\n%1").arg(path));
    });
    connect(saveBtn, &QPushButton::clicked, &dlg, [&]() {
        if (!recalc(true)) return;
        if (direct) saveSchemeInputs({working}, pendingParams, &dlg);
        else saveSchemes(&working, schemeIdx, &dlg);
    });
    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(&dlg, &QDialog::finished, &autoCalcTimer, &QTimer::stop);
    if (needsBarDefaults || !pendingResult.valid || !pendingResult.linkageSnapshotAvailable || !pendingResult.sheetLayoutSnapshotAvailable
        || !pendingResult.sheetDetailsSnapshotAvailable
        || pendingResult.calculationSheetDetailVersion < ElectromagneticEngine::SheetDetailVersion) autoCalcTimer.start(0);

    // 默认占满屏幕工作区，保留标题栏、关闭按钮和还原能力。
    dlg.showMaximized();
    if (dlg.exec() != QDialog::Accepted) return false;
    if (direct) {
        m_params = pendingParams;
        m_config = config;
        resetCalculationInput(working);
        const int index = appendScheme(working, pendingResult);
        m_schemeParams.insert(index, pendingParams);
        row = 0;
    } else {
        original.input = working;
        original.result = pendingResult;
        original.scheme = makeScheme(schemeIdx, working, pendingResult);
        m_schemeData.insert(schemeIdx, original);
        m_schemeParams.insert(schemeIdx, pendingParams);
        m_schemeTable->updateResult(row, original.scheme);
    }
    m_schemeTable->markRow(row);
    confirmSchemeAt(row);
    return true;
}

void EnterCalcPage::onSaveSchemes()
{
    saveSchemes(nullptr, -1, this);
}

void EnterCalcPage::saveSchemes(const CalcInput *editedInput, int editedIndex, QWidget *dialogParent)
{
    if (m_optRunning) {
        QMessageBox::information(this, QStringLiteral("寻优进行中"),
            QStringLiteral("请先结束或停止本轮寻优，再保存当前保留的候选方案。"));
        return;
    }
    if (m_schemeData.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("保存方案库"),
                                 QStringLiteral("当前没有可保存的方案，请先执行快速计算或寻优计算"));
        return;
    }
    // 按方案序号排序收集设计变量（序号即保存顺序）
    QList<int> idxs = m_schemeData.keys();
    std::sort(idxs.begin(), idxs.end());
    QVector<CalcInput> inputs;
    inputs.reserve(idxs.size());
    for (int idx : idxs) {
        inputs.append(editedInput && idx == editedIndex ? *editedInput : m_schemeData.value(idx).input);
    }

    saveSchemeInputs(inputs, m_params, dialogParent);
}

void EnterCalcPage::saveSchemeInputs(const QVector<CalcInput> &inputs, const TransformerParams &params,
                                    QWidget *dialogParent)
{
    const QString defaultName = QStringLiteral("schemes_%1.json")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmm")));
    const QString path = QFileDialog::getSaveFileName(
        dialogParent, QStringLiteral("保存方案库"), defaultName,
        QStringLiteral("方案库文件 (*.json)"));
    if (path.isEmpty()) {
        return;
    }
    if (!SchemeStore::saveSchemes(
            path, inputs,
            QStringLiteral("容量 %1 kVA / 高压 %2 kV / 低压 %3 kV")
                .arg(params.capacity_kVA)
                .arg(params.hvRatedVoltage_kV)
                .arg(params.lvRatedVoltage_kV))) {
        QMessageBox::warning(this, QStringLiteral("保存方案库"),
                             QStringLiteral("保存失败：无法写入文件 %1").arg(path));
        return;
    }
    m_statusBar->setText(QStringLiteral("方案库已保存：%1（%2 个方案）")
                             .arg(QDir::toNativeSeparators(path)).arg(inputs.size()));
}

void EnterCalcPage::onLoadSchemes()
{
    if (m_optRunning) {
        QMessageBox::information(this, QStringLiteral("寻优进行中"),
            QStringLiteral("请先结束或停止本轮寻优，再打开方案库，避免替换本轮候选。"));
        return;
    }
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("打开方案库"), QString(),
        QStringLiteral("方案库文件 (*.json)"));
    if (path.isEmpty()) {
        return;
    }
    bool ok = false;
    const QVector<CalcInput> inputs = SchemeStore::loadSchemes(path, &ok);
    if (!ok || inputs.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("打开方案库"),
                             QStringLiteral("加载失败：文件不存在或不是有效的方案库文件"));
        return;
    }
    for (const CalcInput &in : inputs) {
        if (!in.hasPerformanceCriteria || in.performanceCriteria.standardMode == TransformerParams::StandardMode::Unconfirmed) {
            QMessageBox::warning(this, QStringLiteral("方案指标来源待确认"),
                QStringLiteral("文件中有旧方案或缺少完整指标来源的方案。当前方案表未替换；请先在设计输入页载入并核对来源，再保存新版方案。"));
            return;
        }
        const StructureConfig candidateConfig = calculationConfigForInput(m_config, in);
        const QString reason = calculationScopeError(candidateConfig, ParamTableWidget::paramsForInput(m_params, in), in);
        if (!reason.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("方案库包含不支持的配置"),
                reason + QStringLiteral("。本次未替换当前方案表，请先在设计输入页调整方案。"));
            return;
        }
    }
    // 先完整校验并重算全部方案，任何失败都保留当前方案表和已确认结果。
    struct RestoredScheme { CalcInput input; TransformerParams params; CalcResult result; };
    QVector<RestoredScheme> restored;
    restored.reserve(inputs.size());
    for (int i = 0; i < inputs.size(); ++i) {
        const CalcInput &in = inputs.at(i);
        CalcInput checkedInput = in;
        ParamTableWidget inputTable(this);
        const StructureConfig candidateConfig = calculationConfigForInput(m_config, in);
        inputTable.loadParamsForConfig(ParamTableWidget::paramsForInput(m_params, in),
            candidateConfig, in, candidateConfig.calcMode == StructureConfig::Professional);
        TransformerParams checkedParams;
        QString error;
        if (!inputTable.collectForCalculation(checkedParams, checkedInput, error)) {
            QMessageBox::warning(this, QStringLiteral("打开方案库"),
                QStringLiteral("第 %1 个方案校验失败：%2。当前方案表未替换。")
                    .arg(i + 1).arg(error));
            return;
        }
        CalcResult result;
        if (!m_engine.calcElectromagnetic(checkedInput, result) || !result.valid) {
            QMessageBox::warning(this, QStringLiteral("打开方案库"),
                QStringLiteral("第 %1 个方案计算失败，当前方案表未替换。") .arg(i + 1));
            return;
        }
        restored.append({checkedInput, checkedParams, result});
    }
    if (!m_schemeData.isEmpty()
            && QMessageBox::question(
                   this, QStringLiteral("打开方案库"),
                   QStringLiteral("加载将清空当前方案表中的 %1 个方案，是否继续？")
                       .arg(m_schemeData.size()))
                   != QMessageBox::Yes) {
        return;
    }

    m_schemeTable->clearResults();
    m_schemeData.clear();
    m_schemeParams.clear();
    m_confirmedSchemeIdx = -1;
    for (const RestoredScheme &scheme : restored) {
        const int schemeIdx = appendScheme(scheme.input, scheme.result);
        m_schemeParams.insert(schemeIdx, scheme.params);
    }
    // 自动确认首项，同步结果、打印和报价，避免保留旧方案的数据。
    confirmSchemeAt(0);
    m_statusBar->setText(QStringLiteral("方案库已加载：%1（%2 个方案；已确认首个方案）")
                             .arg(QDir::toNativeSeparators(path)).arg(restored.size()));
}

TransformerParams EnterCalcPage::currentResultParams() const
{
    return ParamTableWidget::paramsForInput(
        m_schemeParams.value(m_confirmedSchemeIdx, m_lastParams), m_lastInput);
}

void EnterCalcPage::confirmSchemeAt(int row)
{
    if (m_optRunning) {
        QMessageBox::information(this, QStringLiteral("寻优进行中"),
            QStringLiteral("请先结束或停止寻优，再确认方案；增强模式会按阶段替换候选表。"));
        return;
    }
    const int schemeIdx = m_schemeTable->item(row, 1)
                              ? m_schemeTable->item(row, 1)->text().toInt() : -1;
    m_confirmedSchemeIdx = schemeIdx;
    m_schemeTable->selectRow(row);

    // 把确认方案切换为"当前方案"：结果面板/打印表/报价单/计算单/
    // CSV 导出等后续输出全部读 m_lastInput/m_emResult，随确认联动变化
    const auto it = m_schemeData.constFind(schemeIdx);
    if (it != m_schemeData.constEnd() && it->result.valid) {
        m_lastInput = it->input;
        m_emResult = it->result;
        m_hasResult = true;
        m_emResultPanel->loadResult(m_emResult);
        updatePrintSheet(currentResultParams(), it->input, it->result);
        // 通知主界面：已确认方案数据同步到产品报价页
        emit schemeConfirmed(currentResultParams(), m_lastInput, m_emResult);
    }

    if (m_schemeIndexSpin) {
        m_schemeIndexSpin->blockSignals(true);
        m_schemeIndexSpin->setValue(schemeIdx > 0 ? schemeIdx : 1);
        m_schemeIndexSpin->blockSignals(false);
    }
    m_statusBar->setText(
        QStringLiteral("已确认方案 %1（本方案材料合计 %2 元），输出打印已更新")
            .arg(schemeIdx)
            .arg(QString::number(m_emResult.cost.materialCost, 'f', 0)));
    m_tabBar->setCurrentIndex(2);
}

void EnterCalcPage::onFilterAdvanced()
{
    if (m_schemeTable->rowCount() == 0) {
        m_statusBar->setText(QStringLiteral("暂无方案可筛选，请先执行计算"));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("高级筛选"));
    auto *form = new QVBoxLayout(&dlg);
    auto *costSpin = new QDoubleSpinBox(&dlg);
    costSpin->setRange(0.0, 1e9);
    costSpin->setDecimals(1);
    costSpin->setSuffix(QStringLiteral(" 元"));
    costSpin->setValue(0.0);
    form->addWidget(new QLabel(QStringLiteral("本方案材料合计上限（0=不限）："), &dlg));
    form->addWidget(costSpin);
    auto *dMinSpin = new QDoubleSpinBox(&dlg);
    dMinSpin->setRange(0.0, 2000.0);
    dMinSpin->setDecimals(0);
    dMinSpin->setSuffix(QStringLiteral(" mm"));
    form->addWidget(new QLabel(QStringLiteral("铁芯直径下限（0=不限）："), &dlg));
    form->addWidget(dMinSpin);
    auto *dMaxSpin = new QDoubleSpinBox(&dlg);
    dMaxSpin->setRange(0.0, 2000.0);
    dMaxSpin->setDecimals(0);
    dMaxSpin->setValue(2000.0);
    dMaxSpin->setSuffix(QStringLiteral(" mm"));
    form->addWidget(new QLabel(QStringLiteral("铁芯直径上限："), &dlg));
    form->addWidget(dMaxSpin);
    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addWidget(btns);
    if (dlg.exec() != QDialog::Accepted) {
        m_statusBar->setText(QStringLiteral("已取消高级筛选"));
        return;
    }
    const double costMax = costSpin->value();
    const double dMin = dMinSpin->value();
    const double dMax = dMaxSpin->value();
    int shown = 0;
    for (int r = 0; r < m_schemeTable->rowCount(); ++r) {
        const double cost = m_schemeTable->item(r, 2)
                                ? m_schemeTable->item(r, 2)->text().toDouble() : 0.0;
        const double dia = m_schemeTable->item(r, 4)
                               ? m_schemeTable->item(r, 4)->text().toDouble() : 0.0;
        const bool ok = (costMax <= 0.0 || cost <= costMax)
                        && (dMin <= 0.0 || dia >= dMin) && dia <= dMax;
        m_schemeTable->setRowHidden(r, !ok);
        if (ok) {
            ++shown;
        }
    }
    m_statusBar->setText(QStringLiteral("高级筛选：成本≤%1、直径 %2~%3，共 %4/%5 个方案")
                             .arg(QString::number(costMax, 'f', 1))
                             .arg(QString::number(dMin, 'f', 0))
                             .arg(QString::number(dMax, 'f', 0))
                             .arg(shown).arg(m_schemeTable->rowCount()));
}

void EnterCalcPage::onFilterPick()
{
    if (m_schemeTable->rowCount() == 0) {
        m_statusBar->setText(QStringLiteral("暂无方案可筛选，请先执行计算"));
        return;
    }
    QStringList cols;
    for (int c = 1; c < m_schemeTable->columnCount(); ++c) {
        const auto *head = m_schemeTable->horizontalHeaderItem(c);
        cols << (head ? head->text().replace(QLatin1Char('\n'), QLatin1Char(' ')) : QString());
    }
    bool ok = false;
    const QString colName = QInputDialog::getItem(
        this, QStringLiteral("选择筛选"), QStringLiteral("筛选列："), cols, 0, false, &ok);
    if (!ok) {
        return;
    }
    const int col = cols.indexOf(colName) + 1;
    const QString val = QInputDialog::getText(
        this, QStringLiteral("选择筛选"),
        QStringLiteral("“%1”等于：").arg(colName), QLineEdit::Normal, QString(), &ok);
    if (!ok || val.isEmpty()) {
        return;
    }
    int shown = 0;
    for (int r = 0; r < m_schemeTable->rowCount(); ++r) {
        const bool hit = m_schemeTable->item(r, col)
                         && m_schemeTable->item(r, col)->text() == val;
        m_schemeTable->setRowHidden(r, !hit);
        if (hit) {
            ++shown;
        }
    }
    m_statusBar->setText(QStringLiteral("选择筛选：%1 = %2，共 %3 个方案")
                             .arg(colName, val).arg(shown));
}

void EnterCalcPage::onFilterCancel()
{
    for (int r = 0; r < m_schemeTable->rowCount(); ++r) {
        m_schemeTable->setRowHidden(r, false);
    }
    m_statusBar->setText(QStringLiteral("已清除全部筛选"));
}

void EnterCalcPage::onSwitchSortColumn()
{
    const QList<int> cols = {2, 3, 4, 6};
    const int i = cols.indexOf(m_sortCol);
    m_sortCol = cols[(i + 1) % cols.size()];
    const auto *head = m_schemeTable->horizontalHeaderItem(m_sortCol);
    m_statusBar->setText(QStringLiteral("排序列已切换为：%1")
                             .arg(head ? head->text().replace(QLatin1Char('\n'), QLatin1Char(' '))
                                       : QString()));
}

void EnterCalcPage::onFindScheme()
{
    if (m_schemeTable->rowCount() == 0) {
        m_statusBar->setText(QStringLiteral("暂无方案可查找，请先执行计算"));
        return;
    }
    bool ok = false;
    const int idx = QInputDialog::getInt(
        this, QStringLiteral("查找方案"), QStringLiteral("方案序号："),
        1, 1, 99999, 1, &ok);
    if (!ok) {
        return;
    }
    for (int r = 0; r < m_schemeTable->rowCount(); ++r) {
        if (m_schemeTable->item(r, 1)
            && m_schemeTable->item(r, 1)->text().toInt() == idx) {
            m_schemeTable->selectRow(r);
            m_schemeTable->scrollToItem(m_schemeTable->item(r, 1));
            m_statusBar->setText(QStringLiteral("已定位方案 %1（第 %2 行）").arg(idx).arg(r + 1));
            return;
        }
    }
    m_statusBar->setText(QStringLiteral("未找到方案 %1").arg(idx));
}

void EnterCalcPage::onMergeSet()
{
    // 设置合并模式：选择合并显示的主要参数列
    onSchemeColumnMenu();
}

void EnterCalcPage::onMergeToggle()
{
    m_mergeOn = !m_mergeOn;
    const QList<int> mainCols = {1, 2, 4, 6, 7, 8, 9, 10, 11};
    for (int c = 1; c < m_schemeTable->columnCount(); ++c) {
        m_schemeTable->setColumnHidden(c, m_mergeOn && !mainCols.contains(c));
    }
    if (m_showMainChk) {
        m_showMainChk->blockSignals(true);
        m_showMainChk->setChecked(m_mergeOn);
        m_showMainChk->blockSignals(false);
    }
    m_statusBar->setText(m_mergeOn ? QStringLiteral("合并模式：开（仅主要参数列）")
                                   : QStringLiteral("合并模式：关（全部参数列）"));
}

void EnterCalcPage::onCompareLibrary()
{
    // 语义：把"当前选中方案"与"已确认方案"（方案库基准）逐参数对比。
    // 基准按方案序号记录（排序/筛选后仍指向同一方案），从 m_schemeData 取完整数据
    const auto itConf = m_schemeData.constFind(m_confirmedSchemeIdx);
    if (m_confirmedSchemeIdx <= 0 || itConf == m_schemeData.constEnd()) {
        QMessageBox::information(this, QStringLiteral("方案库比较"),
                                 QStringLiteral("尚无已确认方案，请先在方案表中点击行内\"选择\"按钮"
                                                 "或打开方案计算单后点\"确认方案\""));
        return;
    }
    const int cur = m_schemeTable->currentRow();
    const int curIdx = (cur >= 0 && m_schemeTable->item(cur, 1))
                           ? m_schemeTable->item(cur, 1)->text().toInt() : -1;
    const auto itCur = m_schemeData.constFind(curIdx);
    if (cur < 0 || curIdx <= 0 || itCur == m_schemeData.constEnd()) {
        QMessageBox::information(this, QStringLiteral("方案库比较"),
                                 QStringLiteral("请先在方案表中选中待比较的方案（不能与已确认方案相同）"));
        return;
    }
    if (curIdx == m_confirmedSchemeIdx) {
        QMessageBox::information(this, QStringLiteral("方案库比较"),
                                 QStringLiteral("当前选中即为已确认方案 %1，请选择其他方案比较")
                                     .arg(curIdx));
        return;
    }

    const OptimizationResult &a = itCur->scheme;    // 当前选中方案
    const OptimizationResult &b = itConf->scheme;   // 已确认方案（基准）
    const auto line = [](const QString &name, double va, double vb, const QString &unit,
                         int prec = 2) {
        return QStringLiteral("%1：%2 %4 ｜ 已确认：%3 %4\n")
            .arg(name)
            .arg(QString::number(va, 'f', prec), QString::number(vb, 'f', prec), unit);
    };
    QString text = QStringLiteral("【待比较】方案 %1  vs  【已确认】方案 %2\n\n")
                       .arg(curIdx).arg(m_confirmedSchemeIdx);
    text += QStringLiteral("待比较价格口径：") + a.costBasis + QLatin1Char('\n');
    text += QStringLiteral("已确认价格口径：") + b.costBasis + QLatin1Char('\n');
    text += QStringLiteral("若两方案采用不同单价，以下成本差额同时包含价格影响，不能只归因于设计改善。\n");
    text += line(QStringLiteral("材料合计（含油箱，本方案口径）"), a.costCuFeOil, b.costCuFeOil,
                 QStringLiteral("元"), 0);
    text += line(QStringLiteral("铁芯导线成本（本方案口径）"), a.costCuFe, b.costCuFe, QStringLiteral("元"), 0);
    text += line(QStringLiteral("铁芯直径"), a.coreD, b.coreD, QStringLiteral("mm"));
    text += line(QStringLiteral("铁芯长轴"), a.coreL, b.coreL, QStringLiteral("mm"));
    text += line(QStringLiteral("低压匝数"), double(a.lvTurns), double(b.lvTurns), QString(), 0);
    text += line(QStringLiteral("高压每层匝数 Y9"), double(a.hvLayers), double(b.hvLayers),
                 QString(), 0);
    text += line(QStringLiteral("主空道尺寸"), a.mainDuct, b.mainDuct, QStringLiteral("mm"));
    const double diff = a.costCuFeOil - b.costCuFeOil;
    text += QStringLiteral("\n结论：待比较方案材料合计比已确认方案%1 %2 元（各自保存的价格口径）")
                .arg(diff <= 0 ? QStringLiteral("低") : QStringLiteral("高"))
                .arg(QString::number(qAbs(diff), 'f', 0));
    QMessageBox::information(this, QStringLiteral("方案库比较"), text);
}

void EnterCalcPage::onShowCountChanged(int count)
{
    for (int r = 0; r < m_schemeTable->rowCount(); ++r) {
        m_schemeTable->setRowHidden(r, r >= count);
    }
    m_statusBar->setText(QStringLiteral("显示数量：%1（共 %2 个方案）")
                             .arg(count).arg(m_schemeTable->rowCount()));
}

void EnterCalcPage::onShowModeChanged(int index)
{
    const QList<int> cols = {2, 3, 4, 6};
    if (index >= 0 && index < cols.size()) {
        m_sortCol = cols[index];
    }
    const auto *head = m_schemeTable->horizontalHeaderItem(m_sortCol);
    m_statusBar->setText(QStringLiteral("显示方式：%1（升/降序将按此列排序）")
                             .arg(head ? head->text().replace(QLatin1Char('\n'), QLatin1Char(' '))
                                       : QString()));
}

void EnterCalcPage::onObserveToggled(bool checked)
{
    if (!checked) {
        return;
    }
    for (int c = 1; c < m_schemeTable->columnCount(); ++c) {
        m_schemeTable->setColumnHidden(c, false);
    }
    if (m_showMainChk) {
        m_showMainChk->blockSignals(true);
        m_showMainChk->setChecked(false);
        m_showMainChk->blockSignals(false);
    }
    m_statusBar->setText(QStringLiteral("观察完整参数：已显示全部参数列"));
}

void EnterCalcPage::onLibIndexChanged(int value)
{
    m_statusBar->setText(QStringLiteral("已选择方案库 %1（当前会话仅方案库 1 可用）").arg(value));
}

void EnterCalcPage::onSchemeIndexChanged(int value)
{
    const int row = value - 1;
    if (row < 0 || row >= m_schemeTable->rowCount()) {
        m_statusBar->setText(QStringLiteral("方案 %1 不存在（共 %2 个方案）")
                                 .arg(value).arg(m_schemeTable->rowCount()));
        return;
    }
    m_schemeTable->selectRow(row);
    m_schemeTable->scrollToItem(m_schemeTable->item(row, 1));
    m_statusBar->setText(QStringLiteral("已选中方案 %1").arg(value));
}

// ---- 输出打印 Tab ----

void EnterCalcPage::onPrintSetup()
{
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("打印设置"));
    auto *form = new QFormLayout(&dlg);
    auto *printerCombo = new QComboBox(&dlg);
    printerCombo->addItem(QStringLiteral("（系统默认打印机）"));
    const auto printers = QPrinterInfo::availablePrinters();
    for (const auto &pi : printers) {
        printerCombo->addItem(pi.printerName());
    }
    if (!m_defaultPrinterName.isEmpty()) {
        const int i = printerCombo->findText(m_defaultPrinterName);
        if (i > 0) {
            printerCombo->setCurrentIndex(i);
        }
    }
    form->addRow(QStringLiteral("默认打印机:"), printerCombo);
    auto *orientCombo = new QComboBox(&dlg);
    orientCombo->addItems({QStringLiteral("纵向"), QStringLiteral("横向")});
    orientCombo->setCurrentIndex(m_landscape ? 1 : 0);
    form->addRow(QStringLiteral("页面方向:"), orientCombo);
    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addWidget(btns);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    m_defaultPrinterName = printerCombo->currentIndex() == 0
                               ? QString() : printerCombo->currentText();
    m_landscape = orientCombo->currentIndex() == 1;
    m_statusBar->setText(QStringLiteral("打印设置已保存：%1 / %2")
                             .arg(m_defaultPrinterName.isEmpty()
                                      ? QStringLiteral("系统默认打印机") : m_defaultPrinterName,
                                  m_landscape ? QStringLiteral("横向") : QStringLiteral("纵向")));
}

void EnterCalcPage::onQuickPrint()
{
    if (!m_printSheet) {
        QMessageBox::information(this, QStringLiteral("计算单尚未生成"),
            QStringLiteral("请先完成计算并确认方案，再预览或打印计算单。"));
        return;
    }
    QPrinter printer(QPrinter::HighResolution);
    if (!m_defaultPrinterName.isEmpty()) {
        printer.setPrinterName(m_defaultPrinterName);
    }
    printer.setPageOrientation(m_landscape ? QPageLayout::Landscape : QPageLayout::Portrait);
    if (!printer.isValid()) {
        QMessageBox::warning(this, QStringLiteral("快速打印"),
                             QStringLiteral("未找到可用打印机，请检查打印机连接"));
        return;
    }
    if (m_printSheet) m_printSheet->printTo(&printer);
    m_statusBar->setText(QStringLiteral("快速打印已发送至打印机: %1")
                             .arg(printer.printerName()));
}

void EnterCalcPage::onPrint()
{
    if (!m_printSheet) {
        QMessageBox::information(this, QStringLiteral("计算单尚未生成"),
            QStringLiteral("请先完成计算并确认方案，再预览或打印计算单。"));
        return;
    }
    QPrinter printer(QPrinter::HighResolution);
    if (!m_defaultPrinterName.isEmpty()) {
        printer.setPrinterName(m_defaultPrinterName);
    }
    printer.setPageOrientation(m_landscape ? QPageLayout::Landscape : QPageLayout::Portrait);
    QPrintDialog dlg(&printer, this);
    dlg.setWindowTitle(QStringLiteral("打印计算单"));
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    if (m_printSheet) m_printSheet->printTo(&printer);
    m_statusBar->setText(QStringLiteral("打印已发送至打印机: %1")
                             .arg(printer.printerName()));
}

void EnterCalcPage::onPrintPreview()
{
    if (!m_printSheet) {
        QMessageBox::information(this, QStringLiteral("计算单尚未生成"),
            QStringLiteral("请先完成计算并确认方案，再预览或打印计算单。"));
        return;
    }
    QPrinter printer(QPrinter::HighResolution);
    if (!m_defaultPrinterName.isEmpty()) {
        printer.setPrinterName(m_defaultPrinterName);
    }
    printer.setPageOrientation(m_landscape ? QPageLayout::Landscape : QPageLayout::Portrait);
    QPrintPreviewDialog preview(&printer, this);
    preview.setWindowTitle(QStringLiteral("打印预览 - 计算单"));
    preview.resize(900, 700);
    connect(&preview, &QPrintPreviewDialog::paintRequested, this,
            [this](QPrinter *p) { if (m_printSheet) m_printSheet->printTo(p); });
    preview.exec();
    m_statusBar->setText(QStringLiteral("打印预览已关闭"));
}

void EnterCalcPage::onExportCsv()
{
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("输出外部文件"),
        QStringLiteral("计算单.csv"),
        QStringLiteral("CSV 文件 (*.csv)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("输出外部文件"),
                             QStringLiteral("无法写入文件: %1").arg(path));
        return;
    }
    // UTF-8 BOM：保证 Excel 直接打开不乱码
    file.write("\xEF\xBB\xBF");
    QTextStream ts(&file);
    ts.setEncoding(QStringConverter::Utf8);
    for (int r = 0; r < m_printTable->rowCount(); ++r) {
        QStringList cells;
        for (int c = 0; c < m_printTable->columnCount(); ++c) {
            const QTableWidgetItem *it = m_printTable->item(r, c);
            // CSV 转义：包含逗号/引号时加引号并转义内部引号
            QString text = it ? it->text() : QString();
            if (text.contains(QLatin1Char(',')) || text.contains(QLatin1Char('"'))) {
                text.replace(QLatin1Char('"'), QStringLiteral("\"\""));
                text = QLatin1Char('"') + text + QLatin1Char('"');
            }
            cells << text;
        }
        ts << cells.join(QLatin1Char(',')) << "\n";
    }
    file.close();
    m_statusBar->setText(QStringLiteral("CSV 已导出: %1").arg(path));
}

void EnterCalcPage::onOpenQuote()
{
    if (!m_hasResult) {
        onRunEmCalc();
        if (!m_hasResult) {
            return;
        }
    }
    const auto &c = m_emResult.cost;
    QString text = QStringLiteral("======== 材料成本明细（本方案口径，非报价） ========\n");
    text += CostBasisNotes::engine(c.useCustomSteelPrice, c.steelPricePerKg, c.steelPriceGrade, c.materialPrices) + QLatin1Char('\n');
    text += QStringLiteral("硅钢片成本: %1 元\n").arg(QString::number(c.steelCost, 'f', 1));
    text += QStringLiteral("高压导线成本: %1 元\n").arg(QString::number(c.hvWireCost, 'f', 1));
    text += QStringLiteral("低压箔成本: %1 元\n").arg(QString::number(c.lvWireCost, 'f', 1));
    text += QStringLiteral("绝缘油成本: %1 元\n").arg(QString::number(c.oilCost, 'f', 1));
    text += QStringLiteral("油箱成本: %1 元\n").arg(QString::number(c.tankCost, 'f', 1));
    text += QStringLiteral("----------------------------------------\n");
    text += QStringLiteral("材料成本合计: %1 元\n").arg(QString::number(c.materialCost, 'f', 1));
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("材料成本明细（本方案口径）"));
    box.setText(text);
    box.setTextFormat(Qt::PlainText);
    box.setFont(QFont(QStringLiteral("Consolas")));
    box.exec();
    m_statusBar->setText(QStringLiteral("本方案材料成本明细已打开"));
}

void EnterCalcPage::onOpenCalcSheet()
{
    if (!m_hasResult) {
        onRunEmCalc();
        if (!m_hasResult) {
            return;
        }
    }
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("计算单 - SB20-M-630-10"));
    dlg.resize(640, 560);
    auto *layout = new QVBoxLayout(&dlg);
    auto *edit = new QPlainTextEdit(&dlg);
    edit->setReadOnly(true);
    edit->setPlainText(EmResultPanel::resultText(m_emResult));
    edit->setFont(QFont(QStringLiteral("Consolas"), 9));
    layout->addWidget(edit);
    dlg.exec();
    m_statusBar->setText(QStringLiteral("计算单已打开"));
}

void EnterCalcPage::onOpenInsulRadiusTable()
{
    if (!m_hasResult) {
        onRunEmCalc();
        if (!m_hasResult) {
            return;
        }
    }
    const auto &in = m_lastInput;
    const auto &w = m_emResult.winding;
    const double lvOuter = in.coreDiameter_mm / 2.0 + w.lvRadial_mm;
    const double hvInner = lvOuter + m_emResult.impedance.lambda_mm - w.hvRadial_mm;
    QString text = QStringLiteral("项目\t数值(mm)\n");
    text += QStringLiteral("铁芯半径\t%1\n").arg(QString::number(in.coreDiameter_mm / 2.0, 'f', 1));
    text += QStringLiteral("低压辐向厚\t%1\n").arg(QString::number(w.lvRadial_mm, 'f', 1));
    text += QStringLiteral("低压外半径\t%1\n").arg(QString::number(lvOuter, 'f', 1));
    text += QStringLiteral("主空道（含绝缘）\t%1\n").arg(QString::number(w.mainDuct_mm, 'f', 1));
    text += QStringLiteral("高压内半径\t%1\n").arg(QString::number(hvInner, 'f', 1));
    text += QStringLiteral("高压辐向厚\t%1\n").arg(QString::number(w.hvRadial_mm, 'f', 1));
    text += QStringLiteral("高压外半径\t%1\n").arg(QString::number(hvInner + w.hvRadial_mm, 'f', 1));
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("绝缘半径表"));
    box.setText(text);
    box.setTextFormat(Qt::PlainText);
    box.setFont(QFont(QStringLiteral("Consolas")));
    box.exec();
    m_statusBar->setText(QStringLiteral("绝缘半径表已打开"));
}

void EnterCalcPage::onOpenCoreSizeTable()
{
    if (!m_hasResult) {
        onRunEmCalc();
        if (!m_hasResult) {
            return;
        }
    }
    const auto &core = m_emResult.core;
    QString text = QStringLiteral("级数\t片宽(mm)\t叠厚(mm)\n");
    const int n = qMin(core.widths_mm.size(), core.stacks_mm.size());
    for (int i = 0; i < n; ++i) {
        text += QStringLiteral("%1\t%2\t%3\n")
                    .arg(i + 1)
                    .arg(QString::number(core.widths_mm[i], 'f', 1),
                         QString::number(core.stacks_mm[i], 'f', 1));
    }
    text += QStringLiteral("----------------------------------------\n");
    text += QStringLiteral("心柱截面: %1 cm²\n").arg(QString::number(core.coreArea_cm2, 'f', 2));
    text += QStringLiteral("铁轭截面: %1 cm²\n").arg(QString::number(core.yokeArea_cm2, 'f', 2));
    text += QStringLiteral("短轴长: %1 mm\n").arg(QString::number(core.minorAxis_mm, 'f', 2));
    text += QStringLiteral("大圆半径: %1 mm\n").arg(QString::number(core.majorRadius_mm, 'f', 2));
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("铁芯尺寸表（叠积）"));
    box.setText(text);
    box.setTextFormat(Qt::PlainText);
    box.setFont(QFont(QStringLiteral("Consolas")));
    box.exec();
    m_statusBar->setText(QStringLiteral("铁芯尺寸表已打开"));
}

void EnterCalcPage::onOpenPerfCompareTable()
{
    if (!m_hasResult) {
        onRunEmCalc();
        if (!m_hasResult) {
            return;
        }
    }
    const auto &r = m_emResult;
    const auto p = currentResultParams();
    QString text = QStringLiteral("项目\t标准值\t计算值\t判定\n");
    const auto line = [&text](const QString &name, double std, double calc,
                              double maxDevPct, double minDevPct, const QString &unit) {
        const double dev = std > 0.0 ? (calc - std) / std * 100.0 : 0.0;
        const bool ok = dev <= maxDevPct && dev >= minDevPct;
        text += QStringLiteral("%1\t%2\t%3\t%4\n")
                    .arg(name,
                         QString::number(std, 'f', 1) + unit,
                         QString::number(calc, 'f', 1) + unit,
                         ok ? QStringLiteral("合格")
                            : QStringLiteral("超差(%1%)").arg(QString::number(dev, 'f', 1)));
    };
    line(QStringLiteral("空载损耗(W)"), p.noLoadLossStd_W, r.core.noLoadLoss_W,
         p.noLoadLossMaxDev_pct, -100.0, QString());
    line(QStringLiteral("负载损耗(W)"), p.loadLossStd_W, r.winding.loadLoss_W,
         p.loadLossMaxDev_pct, -100.0, QString());
    line(QStringLiteral("总损耗(W)"), p.totalLossStd_W,
         r.core.noLoadLoss_W + r.winding.loadLoss_W,
         p.totalLossMaxDev_pct, -100.0, QString());
    line(QStringLiteral("阻抗电压(%)"), p.impedanceVoltageStd_pct, r.impedance.impedance_pct,
         p.impedanceVoltageMaxDev_pct, p.impedanceVoltageMinDev_pct, QString());
    line(QStringLiteral("空载电流(%)"), p.noLoadCurrentStd_pct, r.core.noLoadCurrent_pct,
         p.noLoadCurrentMaxDev_pct, -100.0, QString());
    line(QStringLiteral("油顶层温升(K)"), p.oilTopTempRise_K, r.thermal.oilTopRise_K,
         0.0, -100.0, QString());
    line(QStringLiteral("高压绕组温升(K)"), p.hvCoilTempRise_K, r.thermal.hvWindingRise_K,
         0.0, -100.0, QString());
    line(QStringLiteral("低压绕组温升(K)"), p.lvCoilTempRise_K, r.thermal.lvWindingRise_K,
         0.0, -100.0, QString());
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("性能参数比对表"));
    box.setText(text);
    box.setTextFormat(Qt::PlainText);
    box.setFont(QFont(QStringLiteral("Consolas")));
    box.exec();
    m_statusBar->setText(QStringLiteral("性能参数比对表已打开"));
}

void EnterCalcPage::onExportStackTable()
{
    if (!m_hasResult) {
        onRunEmCalc();
        if (!m_hasResult) {
            return;
        }
    }
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("叠铁铁芯片下料表"),
        QStringLiteral("铁芯片下料表.csv"),
        QStringLiteral("CSV 文件 (*.csv)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("叠铁铁芯片下料表"),
                             QStringLiteral("无法写入文件: %1").arg(path));
        return;
    }
    file.write("\xEF\xBB\xBF");
    QTextStream ts(&file);
    ts.setEncoding(QStringConverter::Utf8);
    ts << QStringLiteral("级数,片宽(mm),叠厚(mm)\n");
    const auto &core = m_emResult.core;
    const int n = qMin(core.widths_mm.size(), core.stacks_mm.size());
    for (int i = 0; i < n; ++i) {
        ts << i + 1 << ',' << QString::number(core.widths_mm[i], 'f', 1)
           << ',' << QString::number(core.stacks_mm[i], 'f', 1) << '\n';
    }
    file.close();
    m_statusBar->setText(QStringLiteral("叠铁铁芯片下料表已导出: %1").arg(path));
}

void EnterCalcPage::onCalcSheetConfig()
{
    if (!m_hasResult) {
        onRunEmCalc();
        if (!m_hasResult) {
            return;
        }
    }
    const auto &in = m_lastInput;
    QString text = QStringLiteral("======== 计算单配置关联 ========\n");
    text += QStringLiteral("容量: %1 kVA\n").arg(QString::number(in.capacity_kVA, 'f', 0));
    text += QStringLiteral("高压/低压: %1/%2 kV\n")
                .arg(QString::number(in.hvRated_kV, 'f', 1),
                     QString::number(in.lvRated_kV, 'f', 2));
    text += QStringLiteral("硅钢牌号: %1（厚 %2 mm）\n")
                .arg(in.steelGrade, QString::number(in.steelThickness_mm, 'f', 2));
    text += QStringLiteral("铁芯直径: %1 mm / 直线长: %2 mm\n")
                .arg(QString::number(in.coreDiameter_mm, 'f', 0),
                     QString::number(in.coreStraight_mm, 'f', 0));
    text += QStringLiteral("低压: %1 匝 / 箔 %2×%3 mm\n")
                .arg(in.lvTurns)
                .arg(QString::number(in.lvFoilThick_mm, 'f', 2),
                     QString::number(in.lvFoilWidth_mm, 'f', 0));
    text += QStringLiteral("高压: 裸线 %1×%2 mm / 总层数 W12: %3 层\n")
                .arg(QString::number(in.hvBareThick_mm, 'f', 2),
                     QString::number(in.hvBareWidth_mm, 'f', 2))
                .arg(in.hvTurnsPerLayer);
    text += QStringLiteral("主空道: %1 mm（纸板 %2 mm）\n")
                .arg(QString::number(in.mainDuctWidth_mm, 'f', 1),
                     QString::number(in.mainDuctInsul_mm, 'f', 1));
    text += QStringLiteral("叠片系数: %1 / 心柱工艺系数: %2 / 铁轭工艺系数: %3\n")
                .arg(QString::number(in.stackFactor, 'f', 2),
                     QString::number(in.coreLossCraftCoef, 'g', 15),
                     QString::number(in.yokeLossCraftCoef, 'g', 15));
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("计算单配置关联"));
    box.setText(text);
    box.setTextFormat(Qt::PlainText);
    box.setFont(QFont(QStringLiteral("Consolas")));
    box.exec();
    m_statusBar->setText(QStringLiteral("计算单配置关联已打开"));
}

void EnterCalcPage::onSaveSoftwareSheet()
{
    onSaveCalcSheet();
}

// 一键导出《计算单》《成本清单》两份文件（需求4.1最终方案导出）：
// 以「图号+型号」为唯一标识命名，保存到用户选择的归档目录
void EnterCalcPage::onExportDocuments()
{
    if (!m_hasResult) {
        onRunEmCalc();
        if (!m_hasResult) {
            return;
        }
    }

    // ---- 导出对话框：图号 + 型号 + 归档目录 ----
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("导出计算单与成本清单"));
    dlg.setFixedWidth(420);
    auto *form = new QFormLayout(&dlg);
    auto *drawingNoEdit = new QLineEdit(&dlg);
    drawingNoEdit->setPlaceholderText(QStringLiteral("如 1BT.520.0001"));
    auto *modelEdit = new QLineEdit(&dlg);
    // 型号取确认方案，不再拼接寻优基准型号或重复的 -M 后缀。
    modelEdit->setText(currentResultParams().productModel);
    auto *dirEdit = new QLineEdit(&dlg);
    dirEdit->setReadOnly(true);
    dirEdit->setText(QDir::homePath());
    auto *browseBtn = new QPushButton(QStringLiteral("浏览..."), &dlg);
    auto *dirRow = new QWidget(&dlg);
    auto *dirLayout = new QHBoxLayout(dirRow);
    dirLayout->setContentsMargins(0, 0, 0, 0);
    dirLayout->setSpacing(4);
    dirLayout->addWidget(dirEdit, 1);
    dirLayout->addWidget(browseBtn);
    form->addRow(QStringLiteral("图号："), drawingNoEdit);
    form->addRow(QStringLiteral("型号："), modelEdit);
    form->addRow(QStringLiteral("归档目录："), dirRow);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(browseBtn, &QPushButton::clicked, this, [this, dirEdit]() {
        const QString dir = QFileDialog::getExistingDirectory(
            this, QStringLiteral("选择归档目录"), dirEdit->text());
        if (!dir.isEmpty()) {
            dirEdit->setText(dir);
        }
    });
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    const QString drawingNo = drawingNoEdit->text().trimmed();
    const QString model = modelEdit->text().trimmed();
    if (drawingNo.isEmpty() || model.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("导出计算单与成本清单"),
                             QStringLiteral("图号和型号不能为空"));
        return;
    }

    // ---- 计算单文本：打印表双栏数据逐行输出 ----
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd hh:mm"));
    QString sheetText = QStringLiteral("变压器电磁计算单\n");
    sheetText += QStringLiteral("========================================\n");
    sheetText += QStringLiteral("图号：%1　型号：%2\n").arg(drawingNo, model);
    sheetText += QStringLiteral("导出时间：%1\n").arg(stamp);
    sheetText += QStringLiteral("========================================\n");
    const PrintOutputData printData = ElectromagneticEngine::buildPrintOutput(m_lastInput, m_emResult);
    for (const auto &row : printData.rows) {
        if (row.isSectionHeader) {
            sheetText += QStringLiteral("---- %1 ----\n").arg(row.leftName);
        } else {
            sheetText += QStringLiteral("%1: %2 %3\t%4: %5 %6\n")
                             .arg(row.leftName, row.leftValue, row.leftUnit,
                                  row.rightName, row.rightValue, row.rightUnit);
        }
    }

    // ---- 成本清单文本：QuoteCalculator 明细 + 汇总 ----
    bool paramOk = false;
    const QuoteParams quoteParams =
        QuoteParams::loadFromFile(QuoteCalculator::defaultParamsPath(), &paramOk);
    const QuoteResult quote =
        QuoteCalculator::calculate(currentResultParams(), m_lastInput, m_emResult,
                                   paramOk ? quoteParams : QuoteParams{});
    QString costText = QStringLiteral("材料成本清单（报价参数口径）\n");
    costText += CostBasisNotes::quote() + QLatin1Char('\n');
    costText += QStringLiteral("========================================\n");
    costText += QStringLiteral("图号：%1　型号：%2\n").arg(drawingNo, model);
    costText += QStringLiteral("导出时间：%1\n").arg(stamp);
    costText += QStringLiteral("========================================\n");
    costText += QStringLiteral("项目\t数量\t单位\t单价\t金额(元)\n");
    for (const QuoteLine &line : quote.lines) {
        costText += QStringLiteral("%1\t%2\t%3\t%4\t%5\n")
                        .arg(line.name,
                             QString::number(line.quantity, 'f', 2),
                             line.unit,
                             QString::number(line.unitPrice, 'f', 2),
                             QString::number(line.amount, 'f', 1));
    }
    costText += QStringLiteral("----------------------------------------\n");
    costText += QStringLiteral("材料成本小计: %1 元\n").arg(QString::number(quote.materialCost, 'f', 1));
    costText += QStringLiteral("费用小计（外购件+人工+管理）: %1 元\n").arg(QString::number(quote.feeCost, 'f', 1));
    costText += QStringLiteral("成本合计: %1 元\n").arg(QString::number(quote.costTotal, 'f', 1));
    costText += QStringLiteral("利润: %1 元\n").arg(QString::number(quote.profit, 'f', 1));
    costText += QStringLiteral("税额: %1 元\n").arg(QString::number(quote.tax, 'f', 1));
    costText += QStringLiteral("含税出厂报价: %1 元\n").arg(QString::number(quote.quotePrice, 'f', 1));

    // ---- 写入两份文件（图号+型号命名，UTF-8 BOM 便于 Excel 打开） ----
    const QString base = QStringLiteral("%1_%2").arg(drawingNo, model);
    const QString sheetPath = QDir(dirEdit->text()).filePath(base + QStringLiteral("_计算单.txt"));
    const QString costPath = QDir(dirEdit->text()).filePath(base + QStringLiteral("_成本清单.txt"));
    const auto writeFile = [this](const QString &path, const QString &text) -> bool {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            QMessageBox::warning(this, QStringLiteral("导出计算单与成本清单"),
                                 QStringLiteral("无法写入文件: %1").arg(path));
            return false;
        }
        file.write("\xEF\xBB\xBF");
        QTextStream ts(&file);
        ts.setEncoding(QStringConverter::Utf8);
        ts << text;
        file.close();
        return true;
    };
    if (!writeFile(sheetPath, sheetText) || !writeFile(costPath, costText)) {
        return;
    }
    m_statusBar->setText(QStringLiteral("已导出：%1 与 %2")
                             .arg(QDir::toNativeSeparators(sheetPath),
                                  QDir::toNativeSeparators(costPath)));
    QMessageBox::information(this, QStringLiteral("导出计算单与成本清单"),
        QStringLiteral("导出成功：\n%1\n%2")
            .arg(QDir::toNativeSeparators(sheetPath),
                 QDir::toNativeSeparators(costPath)));
}

void EnterCalcPage::onSaveCustomSheet()
{
    if (!m_hasResult) {
        onRunEmCalc();
        if (!m_hasResult) {
            return;
        }
    }
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("保存为自定义计算单"),
        QStringLiteral("自定义计算单.csv"),
        QStringLiteral("CSV 文件 (*.csv)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("保存为自定义计算单"),
                             QStringLiteral("无法写入文件: %1").arg(path));
        return;
    }
    file.write("\xEF\xBB\xBF");
    QTextStream ts(&file);
    ts.setEncoding(QStringConverter::Utf8);
    ts << QStringLiteral("分组,参数名称,数值,单位\n");
    const auto groups = EmResultPanel::buildGroups(m_emResult);
    for (const auto &group : groups) {
        for (const auto &r : group.second) {
            ts << group.first << ',' << r[0] << ',' << r[1] << ',' << r.value(2) << '\n';
        }
    }
    file.close();
    m_statusBar->setText(QStringLiteral("自定义计算单已保存: %1").arg(path));
}

int EnterCalcPage::appendScheme(const CalcInput &input, const CalcResult &result)
{
    const OptimizationResult scheme = makeScheme(m_schemeTable->rowCount() + 1, input, result);
    m_schemeTable->addResult(scheme);
    // 保存完整候选（input+result+方案行），供确认方案时取回
    OptimizeCandidate saved;
    saved.input = input;
    saved.result = result;
    saved.scheme = scheme;
    m_schemeData.insert(scheme.schemeIdx, saved);
    return scheme.schemeIdx;
}
