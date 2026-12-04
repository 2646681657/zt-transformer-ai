import copy
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
import xml.etree.ElementTree as ET
import zipfile


ROOT = Path(__file__).resolve().parents[1]
TEMPLATE = ROOT / 'resources/templates/linked_calculation_sheet.xlsx'
NS = {'m': 'http://schemas.openxmlformats.org/spreadsheetml/2006/main'}
# These historical selectors must have no effect, even when malformed.
TUNING_KEYS = (
    'coreWidthOffsets_mm', 'coreSheetCountAdjust', 'designAreaMode',
    'unitIronLossMode', 'centerDistanceAllowance_mm', 'hvLayerInsulCalcFactor',
    'hvMaxTurnsAdjust', 'hvAxialAllowance_mm', 'hvDuctLayerRule',
    'impedanceOutputMode', 'impedanceCalibrationFactor', 'activePartHvWeightMode',
    'thermalFormulaMode', 'lvThermalExtraMode', 'tankRimHighCapacity_mm',
    'tankWallThicknessOverride_mm', 'tankBottomThicknessAdjust_mm',
    'waveLongCountAdjust', 'oilTopCorrection_K',
)


def cell(sheet, address):
    return sheet.find(f'.//m:c[@r="{address}"]', NS)


def formula(sheet, address):
    return cell(sheet, address).find('m:f', NS).text


def export(spec, directory, name='export'):
    source = directory / f'{name}.json'
    output = directory / f'{name}.xlsx'
    source.write_text(json.dumps(spec, ensure_ascii=False), encoding='utf-8')
    result = subprocess.run([
        'powershell.exe', '-NoProfile', '-NonInteractive',
        '-ExecutionPolicy', 'Bypass', '-File',
        str(ROOT / 'resources/scripts/export_calculation_sheet.ps1'),
        '-Template', str(TEMPLATE), '-Spec', str(source), '-Output', str(output),
    ], capture_output=True, text=True, errors='replace', timeout=60)
    if result.returncode:
        raise AssertionError(result.stderr)
    return output


def fixture(number):
    return json.loads((ROOT / f'tests/fixtures/linked-export-scheme{number}.json')
                      .read_text(encoding='utf-8'))

def enterprise_steel():
    data = json.loads((ROOT / 'resources/data/enterprise_steel_materials.json').read_text(encoding='utf-8'))
    return data['grades']

EXCEL_STEEL_GRADES = [
    'B18R065', 'B20R070', '23RK075', '23RK080', '23RK085', '23RK090',
    '23RK095', '27Q110', '27QG100', '30Q120', '30Q130',
]

class LinkedExportFormulaTests(unittest.TestCase):
    def test_core_process_wave_pitch_and_material_subtotal_follow_inputs(self):
        spec = fixture(1)
        spec['input']['yokeWidenTo_mm'] = 175
        spec['input']['yokeWidenStages'] = 2
        spec['input']['yokeSteps_mm'] = [0, 0, -1] + [0] * 17
        spec['wavePitch'] = 60
        spec['input']['conservatorWeight_kg'] = 5
        with tempfile.TemporaryDirectory() as tmp:
            with zipfile.ZipFile(export(spec, Path(tmp))) as archive:
                main = ET.fromstring(archive.read('xl/worksheets/sheet1.xml'))
                core = ET.fromstring(archive.read('xl/worksheets/sheet4.xml'))
                cost = ET.fromstring(archive.read('xl/worksheets/sheet2.xml'))
                info = ET.fromstring(archive.read('xl/worksheets/exportInfo.xml'))
                self.assertIn('$B$250', formula(core, 'C6'))
                self.assertIn('$B$251', formula(core, 'C6'))
                self.assertIn('$B$253', formula(core, 'E6'))
                self.assertIn('($C$5-C7)/2', formula(core, 'E7'))
                self.assertEqual(float(cell(info, 'B250').find('m:v', NS).text), 175)
                self.assertEqual(float(cell(info, 'B251').find('m:v', NS).text), 2)
                self.assertIn('/S47', formula(main, 'S48'))
                self.assertIn('/S47', formula(main, 'S49'))
                self.assertEqual(float(cell(main, 'D18').find('m:v', NS).text), 5)
                self.assertEqual(formula(cost, 'H14'), 'SUM(H5:H9)')
                self.assertIn('H14+SUM(H10:H13)', formula(cost, 'H15'))

    def test_enterprise_steel_follows_workbook_grade_flux_and_capacity(self):
        spec = fixture(1)
        spec['enterpriseSteel'] = enterprise_steel()
        spec['excelSteelGrades'] = EXCEL_STEEL_GRADES
        spec['input']['useBaowuSteel'] = True
        with tempfile.TemporaryDirectory() as tmp:
            with zipfile.ZipFile(export(spec, Path(tmp))) as archive:
                main = ET.fromstring(archive.read('xl/worksheets/sheet1.xml'))
                core = ET.fromstring(archive.read('xl/worksheets/sheet4.xml'))
                cost = ET.fromstring(archive.read('xl/worksheets/sheet2.xml'))
                info = ET.fromstring(archive.read('xl/worksheets/exportInfo.xml'))
                options = ET.fromstring(archive.read('xl/worksheets/sheet3.xml'))
                self.assertIn('F16>1.7', formula(main, 'J16'))
                self.assertIn('$L$180:$L$245', formula(main, 'J16'))
                self.assertAlmostEqual(float(cell(info, 'L180').find('m:v', NS).text), 0.3532385)
                self.assertEqual(cell(options, 'I3').find('m:is/m:t', NS).text, 'B20R070')
                names = [cell(options, f'I{i+2}').find('m:is/m:t', NS).text
                         for i in range(len(EXCEL_STEEL_GRADES))]
                self.assertEqual(names, EXCEL_STEEL_GRADES)
                self.assertEqual(formula(core, 'J2'), '线圈型式!J17')
                control = ET.fromstring(archive.read('xl/ctrlProps/ctrlProp2.xml'))
                self.assertEqual(control.attrib['fmlaRange'], '线圈型式!$I$2:$I$12')
                self.assertIn('P14="B18R065",0.95', formula(main, 'L16'))
                self.assertIn('计算单!H1>=630),1.32', formula(core, 'T25'))
                self.assertIn('计算单!H1>=630),1.32', formula(core, 'W25'))
                self.assertIn('计算单!H1>500,计算单!H1<630),1.34+(1.32-1.34)', formula(core, 'T25'))
                self.assertIn('INDEX(', formula(core, 'I26'))
                self.assertIn('I25', formula(core, 'I26'))
                self.assertEqual(formula(main, 'H16'), 'Sheet1!I26')
                self.assertEqual(formula(main, 'M16'), 'Sheet1!T25')
                for address in ('H16', 'M16'):
                    self.assertEqual(cell(main, address).get('s'), cell(main, 'J16').get('s'))
                self.assertIn('$B$28="宝武首",13.4,12.8', formula(cost, 'D5'))
                self.assertEqual(cell(info, 'B28').find('m:is/m:t', NS).text, '宝武首')
                self.assertEqual(float(cell(info, 'L95').find('m:v', NS).text), 0.21)
    def test_enterprise_ellipse_widths_and_final_stack_stay_linked(self):
        spec = fixture(1)
        spec['input']['coreWidthOverrides_mm'] = [181]
        spec['input']['coreHalfStackOverrides_mm'] = [31] + [None] * 10 + [0]
        spec['ellipseCoreWidthTable'] = json.loads(
            (ROOT / 'resources/data/ellipse_core_widths.json').read_text(encoding='utf-8'))
        with tempfile.TemporaryDirectory() as tmp:
            with zipfile.ZipFile(export(spec, Path(tmp))) as archive:
                main = ET.fromstring(archive.read('xl/worksheets/sheet1.xml'))
                core = ET.fromstring(archive.read('xl/worksheets/sheet4.xml'))
                info = ET.fromstring(archive.read('xl/worksheets/exportInfo.xml'))
                for address in ('G17', 'I19'):
                    self.assertIn('MATCH(H12,', formula(main, address))
                    self.assertIn('),0,ROUND(', formula(main, address))
                self.assertEqual(cell(main, 'G18').find('m:v', NS).text, '31')
                self.assertEqual(cell(core, 'L16').find('m:v', NS).text, '0')
                self.assertIn('计算单!I20', formula(core, 'D19'))
                self.assertEqual(cell(info, 'D53').find('m:v', NS).text, '165')
                self.assertEqual(cell(info, 'D67').find('m:v', NS).text, '235')

    def test_kx_rim_and_insulation_export_stays_linked(self):
        spec = fixture(1)
        spec['input'].update(impedanceKxTrim=0.01, tankRimTrim_mm=1, hvLayerInsul_mm=0.0968)
        spec['cells']['X35'] = '0.0968'
        with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(TEMPLATE) as source:
            original = ET.fromstring(source.read('xl/worksheets/sheet1.xml'))
            with zipfile.ZipFile(export(spec, Path(tmp))) as archive:
                main = ET.fromstring(archive.read('xl/worksheets/sheet1.xml'))
                info = ET.fromstring(archive.read('xl/worksheets/exportInfo.xml'))
                self.assertEqual(formula(main, 'Q22'), formula(original, 'Q22') + "+'导出说明'!$B$12")
                self.assertEqual(formula(main, 'Q32'), formula(original, 'Q32'))
                self.assertEqual(formula(main, 'S32'), "ROUND(Q32+'导出说明'!$B$13,2)")
                self.assertEqual(float(cell(info, 'B12').find('m:v', NS).text), 1)
                self.assertEqual(float(cell(info, 'B13').find('m:v', NS).text), 0.01)
                self.assertEqual(float(cell(main, 'X35').find('m:v', NS).text), 0.0968)
                self.assertEqual(formula(main, 'P43'), formula(original, 'P43').replace('Q32', 'IF(S32=0,Q32,S32)'))
                for address in ('Q26', 'D13', 'D14', 'Q35', 'X42', 'W25'):
                    self.assertEqual(formula(main, address), formula(original, address))

    def test_kx_override_uses_the_empty_cell_next_to_the_formula(self):
        with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(TEMPLATE) as source:
            original = ET.fromstring(source.read('xl/worksheets/sheet1.xml'))
            for value in (0, 1.03):
                spec = fixture(1)
                spec['input']['impedanceKxOverride'] = value
                with zipfile.ZipFile(export(spec, Path(tmp), f'kx-{value}')) as archive:
                    main = ET.fromstring(archive.read('xl/worksheets/sheet1.xml'))
                    self.assertEqual(formula(main, 'Q32'), formula(original, 'Q32'))
                    self.assertEqual(float(cell(main, 'S32').find('m:v', NS).text), value)
                    for address in ('E43', 'P43'):
                        self.assertEqual(formula(main, address),
                                         formula(original, address).replace('Q32', 'IF(S32=0,Q32,S32)'))

    def test_winding_trims_keep_tap_and_duct_dependencies(self):
        spec = fixture(1)
        spec['input']['windingTrims'] = {
            'maxTap': 1, 'minTap': -1, 'hvDuctLayers': [1, 0, 0, 0, 0],
            'lvDuctTurns': [1, 0, 0, 0, 0],
        }
        with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(TEMPLATE) as source:
            original = ET.fromstring(source.read('xl/worksheets/sheet1.xml'))
            with zipfile.ZipFile(export(spec, Path(tmp))) as archive:
                main = ET.fromstring(archive.read('xl/worksheets/sheet1.xml'))
                info = ET.fromstring(archive.read('xl/worksheets/exportInfo.xml'))
                for address, row, adjustment in [('V8', 12, 1), ('AA8', 13, -1), ('Z30', 14, 1), ('AF10', 19, 1)]:
                    self.assertIn(formula(original, address), formula(main, address))
                    self.assertIn(f"'导出说明'!$B${row}", formula(main, address))
                    self.assertEqual(float(cell(info, f'B{row}').find('m:v', NS).text), adjustment)
                for address in ('Y8', 'X8', 'Z8', 'Y9', 'Z35', 'AK10', 'R40', 'R41'):
                    self.assertEqual(formula(main, address), formula(original, address))
                self.assertTrue(formula(main, 'Z30').startswith('IF(Y30>0,'))
                self.assertTrue(formula(main, 'AG10').startswith('IF(AND(AH28>0,AH29>0),'))

    def test_scheme_dimensions_keep_default_formulas_linked(self):
        spec = fixture(1)
        spec['input'].update(tankWallTrim_mm=1, tankBottomTrim_mm=-1,
                             phaseClearanceTrim_mm=0.5)
        spec['wavePitch'] = 42
        with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(TEMPLATE) as source:
            original = ET.fromstring(source.read('xl/worksheets/sheet1.xml'))
            with zipfile.ZipFile(export(spec, Path(tmp))) as archive:
                main = ET.fromstring(archive.read('xl/worksheets/sheet1.xml'))
                info = ET.fromstring(archive.read('xl/worksheets/exportInfo.xml'))
                for address, row, adjustment in [('C14', 9, 1), ('C15', 10, -1), ('B49', 11, 0.5)]:
                    self.assertEqual(formula(main, address),
                                     formula(original, address) + f"+'导出说明'!$B${row}")
                    self.assertEqual(float(cell(info, f'B{row}').find('m:v', NS).text), adjustment)
                self.assertEqual(formula(main, 'B48'), 'B49-B47')
                self.assertEqual(float(cell(main, 'S47').find('m:v', NS).text), 42)

    def test_enterprise_insulation_candidate_uses_5300(self):
        spec = fixture(1)
        spec['input']['useEnterpriseLayerInsulationLimit'] = True
        with tempfile.TemporaryDirectory() as tmp:
            with zipfile.ZipFile(export(spec, Path(tmp))) as archive:
                main = ET.fromstring(archive.read('xl/worksheets/sheet1.xml'))
                self.assertEqual(formula(main, 'X42'), 'CEILING(2*Y9*AC4/(AC9*5300*X35),1)')

    def test_default_formulas_preserve_real_scheme_inputs(self):
        with zipfile.ZipFile(TEMPLATE) as archive:
            template = ET.fromstring(archive.read('xl/worksheets/sheet1.xml'))
            unchanged_parts = {name: archive.read(name) for name in (
                'xl/worksheets/sheet5.xml', 'xl/worksheets/sheet6.xml', 'xl/styles.xml')}
        for number in (1, 2):
            with self.subTest(scheme=number), tempfile.TemporaryDirectory() as tmp:
                spec = fixture(number)
                # A stale caller may still supply the removed oil correction.
                spec['cells']['L51'] = '9'
                output = export(spec, Path(tmp))
                with zipfile.ZipFile(output) as archive:
                    main = ET.fromstring(archive.read('xl/worksheets/sheet1.xml'))
                    info = ET.fromstring(archive.read('xl/worksheets/exportInfo.xml'))
                    for address in ('B9', 'B10', 'B11', 'B12'):
                        entry = cell(info, address)
                        self.assertTrue(entry is None or not entry.findtext('m:is/m:t', '', NS),
                                        'Removed process tuning rows must stay empty')
                    changed = {'V5', 'AA5', 'E43', 'P43', 'S48', 'S49'}
                    if spec['customInsulation']:
                        changed.update(('X14', 'Z14'))
                    if spec['manualCurrent']:
                        changed.add('O9')
                    if spec['wavePitch'] != 41:
                        changed.add('S47')
                    for target in template.findall('.//m:c[m:f]', NS):
                        address = target.attrib['r']
                        if address in changed:
                            continue
                        self.assertEqual(formula(main, address), formula(template, address), address)
                    self.assertEqual(formula(main, 'X42'), 'CEILING(2*Y9*AC4/(AC9*4900*X35),1)')
                    self.assertEqual(formula(main, 'AA28'), 'ROUND(AA26*1.01/5,0)*5+1')
                    self.assertEqual(formula(main, 'V8'), 'ROUND(V6/AC4,0)')
                    self.assertEqual(formula(main, 'R10'), 'Q35')
                    self.assertIn('P43', formula(main, 'Q35'))
                    self.assertEqual(float(cell(main, 'L51').find('m:v', NS).text), 6)
                    for address in ('H12', 'K12', 'M12', 'X13', 'Z13', 'AF14',
                                    'AJ14', 'W12', 'AH8', 'X35', 'F24', 'H25',
                                    'J23', 'J26', 'AG12', 'AJ12'):
                        self.assertEqual(float(cell(main, address).find('m:v', NS).text),
                                         float(spec['cells'][address]), address)
                    self.assertEqual(formula(main, 'V5'), 'Y5*(1+L3*N3)')
                    self.assertIn('$B$8', formula(main, 'AA5'))
                    if number == 2:
                        self.assertEqual(float(cell(main, 'S47').find('m:v', NS).text),
                                         spec['wavePitch'])
                    if spec['customInsulation']:
                        self.assertIn('$B$7', formula(main, 'X14'))
                    for name, content in unchanged_parts.items():
                        self.assertEqual(archive.read(name), content, name)
                    book = ET.fromstring(archive.read('xl/workbook.xml'))
                    self.assertEqual(book.find('m:calcPr', NS).get('fullCalcOnLoad'), '1')
                    for name in archive.namelist():
                        if name.startswith('xl/worksheets/') and name.endswith('.xml'):
                            sheet = ET.fromstring(archive.read(name))
                            self.assertFalse(sheet.findall('.//m:c[@t="e"]', NS), name)
                    self.assertFalse(any(n.startswith('xl/externalLinks/') for n in archive.namelist()))

    def test_legacy_formula_tuning_cannot_change_exported_calculation(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            for number in (1, 2):
                original = fixture(number)
                variants = [original, copy.deepcopy(original), copy.deepcopy(original)]
                for key in TUNING_KEYS:
                    variants[1]['input'].pop(key, None)
                    variants[2]['input'][key] = 'obsolete-invalid-value'
                parts = []
                for index, spec in enumerate(variants):
                    output = export(spec, directory, f'scheme{number}-{index}')
                    with zipfile.ZipFile(output) as archive:
                        # Snapshots intentionally retain historical provenance; calculation must ignore it.
                        parts.append({n: archive.read(n) for n in archive.namelist()
                                      if n.startswith('xl/worksheets/') and n.endswith('.xml')})
                with self.subTest(scheme=number):
                    self.assertEqual(parts[0], parts[1])
                    self.assertEqual(parts[0], parts[2])

    @unittest.skipUnless(os.environ.get('LINKED_EXPORT_EXCEL_QA') == '1',
                         'Set LINKED_EXPORT_EXCEL_QA=1 for independent Excel recalculation')
    def test_excel_recalculation_has_no_errors_or_hashes_and_remains_linked(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            width_table = json.loads(
                (ROOT / 'resources/data/ellipse_core_widths.json').read_text(encoding='utf-8'))
            outputs = []
            for n in (1, 2):
                spec = fixture(n)
                spec['ellipseCoreWidthTable'] = width_table
                spec['enterpriseSteel'] = enterprise_steel()
                spec['excelSteelGrades'] = EXCEL_STEEL_GRADES
                outputs.append(export(spec, directory, f'scheme{n}'))
            script = directory / 'recalculate.ps1'
            script.write_text(r'''
param([string]$First,[string]$Second)
$ErrorActionPreference='Stop'
$excel=New-Object -ComObject Excel.Application
$excel.Visible=$false
$excel.DisplayAlerts=$false
$excel.AskToUpdateLinks=$false
try {
 foreach($path in @($First,$Second)) {
  $book=$excel.Workbooks.Open($path,0,$false)
  try {
   $sheet=$book.Worksheets.Item(1)
   $cost=$book.Worksheets.Item(2)
   $core=$book.Worksheets.Item(4)
   $excel.CalculateFullRebuild()
   $expectedFactor=if($sheet.Range('H1').Value2 -ge 630){1.32}else{1.34}
   if($core.Range('T25').Value2 -ne $expectedFactor -or $core.Range('W25').Value2 -ne $expectedFactor){throw 'Private supplier coefficient did not follow capacity'}
   if($cost.Range('D5').Value2 -ne 12.8){throw 'Missing private supplier price'}
   $info=$book.Worksheets.Item('导出说明')
   $originalWiden=$info.Range('B250').Value2
   $originalStages=$info.Range('B251').Value2
   $originalStep=$info.Range('B253').Value2
   $info.Range('B250').Value2=195
   $info.Range('B251').Value2=1
   $info.Range('B253').Value2=-1
   $excel.CalculateFullRebuild()
   if($core.Range('C6').Value2 -ne 195 -or $core.Range('C7').Value2 -ne $core.Range('B7').Value2){throw 'Yoke widening width or stage count did not recalculate'}
   if($core.Range('E6').Value2 -ne ($core.Range('C5').Value2-195)/2){throw 'Automatic yoke step did not recalculate'}
   $info.Range('B250').Value2=$originalWiden
   $info.Range('B251').Value2=$originalStages
   $info.Range('B253').Value2=$originalStep
   $pitch=$sheet.Range('S47').Value2
   $sheet.Range('S47').Value2=60
   $excel.CalculateFullRebuild()
   if($sheet.Range('S48').Value2 -ne ([Math]::Floor(($sheet.Range('H26').Value2-90)/60)+1) -or $sheet.Range('S49').Value2 -ne ([Math]::Floor(($sheet.Range('F25').Value2-90)/60)+1)){throw 'Wave counts did not follow edited pitch'}
   if($cost.Range('H14').Value2 -ne $excel.WorksheetFunction.Sum($cost.Range('H5:H9'))){throw 'Five-material subtotal is incorrect'}
   if($info.Range('B31').Value2 -ne $cost.Range('H14').Value2+$excel.WorksheetFunction.Sum($cost.Range('H10:H13'))){throw 'Inclusive material total omits additional charges'}
   $sheet.Range('S47').Value2=$pitch
   $excel.CalculateFullRebuild()
   $area=$sheet.Range('F14').Value2
   foreach($pass in @(0,1)) {
    if($pass -eq 1){$sheet.Range('H12').Value2=$sheet.Range('H12').Value2+5;$excel.CalculateFullRebuild();if($sheet.Range('F14').Value2 -eq $area){throw 'Core dimension no longer linked'}}
    $diameter=$sheet.Range('H12').Value2
    $expectedWidth=70+5*[Math]::Floor(($diameter-70)/5)-5
    if($sheet.Range('G17').Value2 -ne $expectedWidth){throw 'First core width does not follow H12'}
    foreach($c in $sheet.Range('A1:AL55').Cells) {
     if($c.Text -match '^#+$'){throw ('Hash display at '+$c.Address())}
     if($excel.WorksheetFunction.IsError($c)){throw ('Formula error at '+$c.Address()+': '+$c.Text)}
    }
    if($sheet.Range('R10').Value2 -ne $sheet.Range('Q35').Value2){throw 'Impedance must use Q35 directly'}
   }
   $book.Worksheets.Item(3).Range('J2').Value2=5
   $excel.CalculateFullRebuild()
   if($sheet.Range('P14').Value2 -ne '23RK085' -or $sheet.Range('L16').Value2 -ne 0.96 -or $core.Range('T25').Value2 -ne 1.17 -or $cost.Range('D5').Value2 -ne 10.3){throw 'Enterprise values did not follow a material grade change'}
   $book.Worksheets.Item(3).Range('J2').Value2=1
   $sheet.Range('H1').Value2=565
   $sheet.Range('H12').Value2=172.5
   $excel.CalculateFullRebuild()
   if([Math]::Abs($core.Range('T25').Value2-1.33) -gt 0.0000001 -or $sheet.Range('G17').Value2 -ne 168){throw 'Capacity or width interpolation did not recalculate'}
   $sheet.Range('H12').Value2=72.5
   $excel.CalculateFullRebuild()
   if($sheet.Range('L17').Value2 -ne 0){throw 'Inactive width was interpolated from a zero row'}
   $excel.ActiveWorkbook.Worksheets.Item('导出说明').Range('B28').Value2='宝武首'
   $sheet.Range('H1').Value2=630
   $sheet.Range('H12').Value2=170
   $excel.CalculateFullRebuild()
   if($core.Range('T25').Value2 -ne 1.27 -or $core.Range('W25').Value2 -ne 1.27 -or $cost.Range('D5').Value2 -ne 13.4){throw 'Baowu supplier did not recalculate'}
   $book.Worksheets.Item(3).Range('J2').Value2=10
   $excel.CalculateFullRebuild()
   if($core.Range('T25').Value2 -ne 1.15 -or $cost.Range('D5').Value2 -ne 8.5){throw 'Unavailable Baowu selection did not fall back to private steel'}
   $book.Worksheets.Item(3).Range('J2').Value2=2
   $sheet.Range('F16').Value2=1.7
   $excel.CalculateFullRebuild()
   if($sheet.Range('P14').Value2 -ne 'B20R070' -or $core.Range('J2').Value2 -ne 0.2){throw 'New grade or thickness did not follow the dropdown'}
   $expectedMagnetization=$book.Worksheets.Item('导出说明').Range('M245').Value2
   if([Math]::Abs($sheet.Range('J16').Value2-$expectedMagnetization) -gt 0.00051){throw 'Incorrect magnetization at 1.70 T'}
   $sheet.Range('F16').Value2=1.701
   $excel.CalculateFullRebuild()
   if(!$excel.WorksheetFunction.IsError($sheet.Range('J16'))){throw 'Magnetization above 1.70 T must be unavailable'}
  } finally {$book.Close($false)}
 }
 Write-Output 'Both schemes recalculated and linked: no formula errors or hash displays'
} finally {$excel.Quit();[void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($excel)}
''', encoding='utf-8-sig')
            result = subprocess.run([
                'powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy',
                'Bypass', '-File', str(script), '-First', str(outputs[0]),
                '-Second', str(outputs[1]),
            ], capture_output=True, text=True, errors='replace', timeout=120)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == '__main__':
    unittest.main()
