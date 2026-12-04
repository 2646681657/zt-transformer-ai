param([string]$Template,[string]$Spec,[string]$Output)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$specData=Get-Content -LiteralPath $Spec -Raw -Encoding UTF8 | ConvertFrom-Json
Copy-Item -LiteralPath $Template -Destination $Output
(Get-Item -LiteralPath $Output).IsReadOnly=$false
$zip=[IO.Compression.ZipFile]::Open($Output,[IO.Compression.ZipArchiveMode]::Update)
function Read-Part($name) { $stream=$zip.GetEntry($name).Open();$r=[IO.StreamReader]::new($stream,[Text.Encoding]::UTF8);try{return $r.ReadToEnd()}finally{$r.Dispose()} }
function Write-Part($name,$text) { $old=$zip.GetEntry($name);if($old){$old.Delete()};$entry=$zip.CreateEntry($name);$writer=[IO.StreamWriter]::new($entry.Open(),[Text.UTF8Encoding]::new($false));try{$writer.Write($text)}finally{$writer.Dispose()} }
$ns='http://schemas.openxmlformats.org/spreadsheetml/2006/main'
$trimFields=@(
 @{address='C14'; key='tankWallTrim_mm'; label='箱壁厚度增减量(mm)'; row=9},
 @{address='C15'; key='tankBottomTrim_mm'; label='箱底厚度增减量(mm)'; row=10},
 @{address='B49'; key='phaseClearanceTrim_mm'; label='相间净距增减量(mm)'; row=11}
)
$hasTrim=$false
foreach($trim in $trimFields) {
 $trim.value=[double]($specData.input.($trim.key))
 if($trim.value -ne 0){$hasTrim=$true}
}
$winding=$specData.input.windingTrims
if($winding){
 $trimFields+=@(
  @{address='V8'; label='高压最大分接增减量(匝)'; row=12; value=[int]$winding.maxTap},
  @{address='AA8'; label='高压最小分接增减量(匝)'; row=13; value=[int]$winding.minTap}
 )
 $hvLayers=@($winding.hvDuctLayers)
 $lvTurns=@($winding.lvDuctTurns)
 $lowVoltageAddresses=@('AF10','AG10','AH10','AI10','AJ10')
 $activeDucts=@()
 for($i=0;$i -lt 5;$i++){
  $activeDucts+=('AH'+(28+$i)+'>0')
  $lvCondition=if($i -eq 0){$activeDucts[0]}else{'AND('+($activeDucts -join ',')+')'}
  $trimFields+=@{address=('Z'+(30+$i)); label="高压第$($i+1)油道增减量(层)"; row=(14+$i); value=[int]$hvLayers[$i]; condition=('Y'+(30+$i)+'>0')}
  $trimFields+=@{address=$lowVoltageAddresses[$i]; label="低压第$($i+1)油道前分段增减量(匝)"; row=(19+$i); value=[int]$lvTurns[$i]; condition=$lvCondition}
 }
 $trimFields=@($trimFields | Sort-Object { $_.row })
 $hasTrim=$true
}
$rimOverride=$specData.input.tankRimOverride_mm
$kxOverride=$specData.input.impedanceKxOverride
$rimTrim=if($null -eq $rimOverride){[double]$specData.input.tankRimTrim_mm}else{0}
$kxTrim=if($null -eq $kxOverride){[double]$specData.input.impedanceKxTrim}else{0}
if($rimTrim -ne 0){
 $trimFields+=@{address='Q22'; label='箱沿高度增减量(mm)'; row=(9+$trimFields.Count); value=$rimTrim}
 $hasTrim=$true
}
if($kxTrim -ne 0){
 $trimFields+=@{address='S32'; label='漏磁修正系数Kx增减量'; row=(9+$trimFields.Count); value=$kxTrim}
 $hasTrim=$true
}
function Set-Cell($doc,$address,$value,$allowFormula=$false) {
 $manager=[Xml.XmlNamespaceManager]::new($doc.NameTable);$manager.AddNamespace('m',$ns)
 $cell=$doc.SelectSingleNode("//m:c[@r='$address']",$manager)
 if(!$cell){throw "Template cell missing: $address"}
 if($cell.SelectSingleNode('m:f',$manager) -and !$allowFormula){return}
 while($cell.HasChildNodes){[void]$cell.RemoveChild($cell.FirstChild)}
 [void]$cell.RemoveAttribute('t')
 $number=0.0
 if([double]::TryParse([string]$value,[Globalization.NumberStyles]::Float,[Globalization.CultureInfo]::InvariantCulture,[ref]$number)) {
  $v=$doc.CreateElement('v',$ns);$v.InnerText=$number.ToString('R',[Globalization.CultureInfo]::InvariantCulture);[void]$cell.AppendChild($v)
 } else {
  $cell.SetAttribute('t','inlineStr');$is=$doc.CreateElement('is',$ns);$t=$doc.CreateElement('t',$ns);$t.InnerText=[string]$value;[void]$is.AppendChild($t);[void]$cell.AppendChild($is)
 }
}
function Set-Formula($doc,$address,$expression) {
 $manager=[Xml.XmlNamespaceManager]::new($doc.NameTable)
 $manager.AddNamespace('m',$ns)
 $cell=$doc.SelectSingleNode("//m:c[@r='$address']",$manager)
 Set-Cell $doc $address 0 $true
 $formula=$doc.CreateElement('f',$ns)
 $formula.InnerText=$expression
 [void]$cell.PrependChild($formula)
}
function Excel-Number($number) {
 return ([double]$number).ToString('R',[Globalization.CultureInfo]::InvariantCulture)
}
function Curve-Formula($flux,$column,$firstRow,$count) {
 $lastRow=$firstRow+$count-1
 $upper=Excel-Number ([math]::Round(1.05+($count-1)*0.01,2))
 $range="'导出说明'!"+'$'+$column+'$'+$firstRow+':$'+$column+'$'+$lastRow
 $position="(($flux-1.05)/0.01)"
 $index="MIN($($count-1),INT(ROUND($position,9))+1)"
 $low="INDEX($range,$index)"
 $high="INDEX($range,$index+1)"
 return "IF(OR($flux<1.05,$flux>$upper),NA(),$low+($high-$low)*($position-$index+1))"
}
function Craft-Formula($bands) {
 $capacity='计算单!H1'
 $factor='NA()'
 $previous=$null
 foreach($band in $bands){
  $number=Excel-Number $band[2]
  if($null -ne $previous -and $null -ne $previous[1] -and $null -ne $band[0] -and $previous[1] -lt $band[0]){
   $lower=Excel-Number $previous[1]
   $upper=Excel-Number $band[0]
   $lowerFactor=Excel-Number $previous[2]
   $interpolated="$lowerFactor+($number-$lowerFactor)*(($capacity-$lower)/($upper-$lower))"
   $factor="IF(AND($capacity>$lower,$capacity<$upper),$interpolated,$factor)"
  }
  $conditions=@()
  if($null -ne $band[0]){$conditions+="$capacity>=$(Excel-Number $band[0])"}
  if($null -ne $band[1]){$conditions+="$capacity<=$(Excel-Number $band[1])"}
  if($conditions.Count -eq 0){$factor=$number}
  else{$factor="IF(AND($($conditions -join ',')),$number,$factor)"}
  $previous=$band
 }
 return $factor
}
$enterpriseGrades=@($specData.enterpriseSteel.psobject.Properties | Sort-Object Name)
$ellipseWidths=$specData.ellipseCoreWidthTable
$widthCells=@('G17','H17','I17','J17','K17','L17','M17','N17','O17','Q17','S17','F19','G19','H19','I19')
$stackCells=@('G18','H18','I18','J18','K18','L18','M18','N18','O18','Q18','S18','F20','G20','H20','I20')
try {
 [xml]$sheet=Read-Part 'xl/worksheets/sheet1.xml'
 foreach($p in $specData.cells.psobject.Properties){Set-Cell $sheet $p.Name $p.Value}
 Set-Cell $sheet 'D18' ([double]$specData.input.conservatorWeight_kg) $true
 Set-Cell $sheet 'D18' ([double]$specData.input.conservatorWeight_kg) $true
 if($specData.manualCurrent){Set-Cell $sheet 'O9' $specData.currentStandard $true}
 if($specData.wavePitch -ne 41){Set-Cell $sheet 'S47' $specData.wavePitch $true}
 $tapManager=[Xml.XmlNamespaceManager]::new($sheet.NameTable);$tapManager.AddNamespace('m',$ns)
 $yokeWidenTo=if($null -ne $specData.input.yokeWidenTo_mm){[double]$specData.input.yokeWidenTo_mm}else{180.0}
 $yokeWidenStages=if($null -ne $specData.input.yokeWidenStages){[int]$specData.input.yokeWidenStages}else{3}
 $yokeSteps=@(0,-1,-1,-1,0,0,5,10,15,25,35,-1,-1,-1,0,0)
 if($specData.input.yokeSteps_mm){$yokeSteps=@($specData.input.yokeSteps_mm)}
 if($enterpriseGrades.Count -gt 0){
  $corePath='xl/worksheets/sheet4.xml'
  $costPath='xl/worksheets/sheet2.xml'
  [xml]$coreSheet=Read-Part $corePath
  [xml]$costSheet=Read-Part $costPath
  $stackFormula=Excel-Number $specData.input.stackFactor
  $coreCraft=Excel-Number $specData.input.coreLossCraftCoef
  $yokeCraft=Excel-Number $specData.input.yokeLossCraftCoef
  $priceFormula='17'
  $lossFormulas=@{I25='0.48488'; O25='0.466735'}
  $magFormula=$sheet.SelectSingleNode("//m:c[@r='J16']/m:f",$tapManager).InnerText
  for($g=0;$g -lt $enterpriseGrades.Count;$g++){
   $grade=$enterpriseGrades[$g].Name
   $data=$enterpriseGrades[$g].Value
   $gradeTest='计算单!P14="'+$grade+'"'
   $stackFormula='IF(P14="'+$grade+'",'+(Excel-Number $data.stackFactor)+','+$stackFormula+')'
   $unitPrice=if($data.private){Excel-Number $data.private.pricePerKg}else{'NA()'}
   $factor=Craft-Formula $data.private.craftBands
   if($data.baowuShougang.craftBands.Count -gt 0){
    $isBaowu="'导出说明'!" + '$B$28="宝武首"'
    $unitPrice="IF($isBaowu,$(Excel-Number $data.baowuShougang.pricePerKg),$unitPrice)"
    $factor="IF($isBaowu,$(Craft-Formula $data.baowuShougang.craftBands),$factor)"
   }
   $priceFormula="IF($gradeTest,$unitPrice,$priceFormula)"
   $coreCraft="IF($gradeTest,$factor,$coreCraft)"
   $yokeCraft="IF($gradeTest,$factor,$yokeCraft)"
   $col=[string][char](67+$g)
   foreach($flux in @('I25','O25')){
    $lossFormulas[$flux]="IF($gradeTest,$(Curve-Formula $flux $col 95 $data.losses.Count),$($lossFormulas[$flux]))"
   }
   if($data.magnetization.Count -gt 1){
    $magFormula='IF(P14="'+$grade+'",ROUND('+(Curve-Formula 'F16' $col 180 $data.magnetization.Count)+',3),'+$magFormula+')'
   }
  }
  Set-Formula $sheet 'J16' $magFormula
  if($specData.excelSteelGrades){Set-Formula $coreSheet 'J2' '线圈型式!J17'}
  if($specData.input.useCustomSteelPrice -and $specData.input.steelPriceGrade){
   $manualGrade=$specData.input.steelPriceGrade
   $manualPrice=Excel-Number $specData.input.steelPricePerKg
   $priceFormula='IF(计算单!P14="'+$manualGrade+'",'+$manualPrice+','+$priceFormula+')'
  }
  Set-Formula $sheet 'L16' $stackFormula
  Set-Formula $coreSheet 'T25' $coreCraft
  Set-Formula $coreSheet 'W25' $yokeCraft
  Set-Formula $coreSheet 'I26' $lossFormulas.I25
  Set-Formula $coreSheet 'O26' $lossFormulas.O25
  Set-Formula $costSheet 'D5' $priceFormula
  Set-Formula $costSheet 'H5' 'ROUND(G5*D5,0)'
  Write-Part $corePath $coreSheet.OuterXml
  Write-Part $costPath $costSheet.OuterXml
 }
 [xml]$coreSheet=Read-Part 'xl/worksheets/sheet4.xml'
 for($stage=0;$stage -lt 16;$stage++){
  $rowNumber=$stage+5
  $width="B$rowNumber"
  $widenTo="'导出说明'!"+'$B$250'
  $widenStages="'导出说明'!"+'$B$251'
  $widthFormula=if($stage -eq 0){$width}else{"IF(AND($stage<=$widenStages,$width<$widenTo),$widenTo,$width)"}
  Set-Formula $coreSheet "C$rowNumber" $widthFormula
  $step="'导出说明'!"+'$B$'+($stage+252)
  Set-Formula $coreSheet "E$rowNumber" ('IF('+$step+'<0,($C$5-C'+$rowNumber+")/2,$step)")
 }
 Write-Part 'xl/worksheets/sheet4.xml' $coreSheet.OuterXml
 foreach($address in @('S48','S49')){
  $waveFormula=$sheet.SelectSingleNode("//m:c[@r='$address']/m:f",$tapManager)
  $waveFormula.InnerText=$waveFormula.InnerText.Replace('/41','/S47')
 }
 [xml]$costSheet=Read-Part 'xl/worksheets/sheet2.xml'
 Set-Cell $costSheet 'A14' '五项主要材料合计' $true
 Set-Formula $costSheet 'H14' 'SUM(H5:H9)'
 Set-Formula $costSheet 'H15' 'ROUND((H14+SUM(H10:H13))/J15/100,0)*100'
 Write-Part 'xl/worksheets/sheet2.xml' $costSheet.OuterXml
 $sheet.SelectSingleNode("//m:c[@r='V5']/m:f",$tapManager).InnerText='Y5*(1+L3*N3)'
 Set-Cell $sheet 'S32' ([double]$kxOverride) $true
 foreach($address in @('E43','P43')){
  $kxDependent=$sheet.SelectSingleNode("//m:c[@r='$address']/m:f",$tapManager)
  $kxDependent.InnerText=$kxDependent.InnerText.Replace('Q32','IF(S32=0,Q32,S32)')
 }
 $sheet.SelectSingleNode("//m:c[@r='AA5']/m:f",$tapManager).InnerText="Y5*(1-'导出说明'!`$B`$8*N3)"
 if($hasTrim){
  foreach($trim in $trimFields){
   if($trim.address -eq 'S32'){
    $kxCell=$sheet.SelectSingleNode("//m:c[@r='S32']",$tapManager)
    $legacyFormula=$sheet.CreateElement('f',$ns)
    $legacyFormula.InnerText="ROUND(Q32+'导出说明'!`$B`$$($trim.row),2)"
    [void]$kxCell.PrependChild($legacyFormula)
    continue
   }
   $formula=$sheet.SelectSingleNode("//m:c[@r='$($trim.address)']/m:f",$tapManager)
   $original=$formula.InnerText
   $adjusted=$original+"+'导出说明'!`$B`$$($trim.row)"
   if($trim.ContainsKey('decimals')){$adjusted="ROUND($adjusted,$($trim.decimals))"}
   $formula.InnerText=if($trim.condition){"IF($($trim.condition),$adjusted,$original)"}else{$adjusted}
  }
 }
 if($null -ne $rimOverride){Set-Cell $sheet 'Q22' $rimOverride $true}
 if($ellipseWidths.Count -gt 0){
  $lastRow=32+$ellipseWidths.Count
  $range="'导出说明'!" + '$C$33:$R$' + $lastRow
  $diameters="'导出说明'!" + '$C$33:$C$' + $lastRow
  $lowerIndex="MATCH(H12,$diameters,1)"
  $upperIndex="MIN($lowerIndex+1,$($ellipseWidths.Count))"
  $lowerDiameter="INDEX($diameters,$lowerIndex)"
  $upperDiameter="INDEX($diameters,$upperIndex)"
  $minimum=$ellipseWidths[0][0]
  $maximum=$ellipseWidths[$ellipseWidths.Count-1][0]
  $ellipse='F4="椭圆形"'
  for($i=0;$i -lt $widthCells.Count;$i++){
   $width=$widthCells[$i]
   $stack=$stackCells[$i]
   $widthFormula=$sheet.SelectSingleNode("//m:c[@r='$width']/m:f",$tapManager).InnerText
   $stackFormula=$sheet.SelectSingleNode("//m:c[@r='$stack']/m:f",$tapManager).InnerText
   $lowerWidth="INDEX($range,$lowerIndex,$($i+2))"
   $upperWidth="INDEX($range,$upperIndex,$($i+2))"
   $interpolated="ROUND($lowerWidth+($upperWidth-$lowerWidth)*((H12-$lowerDiameter)/($upperDiameter-$lowerDiameter)),0)"
   $lookup="IF(H12=$lowerDiameter,$lowerWidth,IF(OR($lowerWidth=0,$upperWidth=0),0,$interpolated))"
   Set-Formula $sheet $width "IF($ellipse,IF(OR(H12<$minimum,H12>$maximum),NA(),$lookup),$widthFormula)"
   Set-Formula $sheet $stack "IF(AND($ellipse,${width}=0),0,$stackFormula)"
  }
  for($i=12;$i -le 13;$i++){
   $width=$widthCells[$i]
   $stack=$stackCells[$i]
   $key="yokePiece$($i-10)Stack_mm"
   $fallback=if($i -eq 12){1.5}else{2.0}
   $value=if($null -eq $specData.input.$key){$fallback}else{[double]$specData.input.$key}
   $number=$value.ToString('R',[Globalization.CultureInfo]::InvariantCulture)
   $stackFormula=$sheet.SelectSingleNode("//m:c[@r='$stack']/m:f",$tapManager).InnerText
   Set-Formula $sheet $stack "IF($ellipse,IF(${width}=0,0,$number),$stackFormula)"
  }
 }
 $stackOverrides=$specData.input.coreHalfStackOverrides_mm
 if($false -eq $specData.input.yokePiece1Auto -and $null -ne $specData.input.yokePiece1Stack_mm){
   if($ellipseWidths.Count -gt 0){
    $number=([double]$specData.input.yokePiece1Stack_mm).ToString('R',[Globalization.CultureInfo]::InvariantCulture)
    Set-Formula $sheet 'F20' "IF(AND($ellipse,F19=0),0,$number)"
   }else{Set-Cell $sheet 'F20' $specData.input.yokePiece1Stack_mm $true}
 }
 if($null -ne $stackOverrides){
   for($i=0;$i -lt [Math]::Min($stackOverrides.Count,$stackCells.Count);$i++){
    if($null -ne $stackOverrides[$i]){Set-Cell $sheet $stackCells[$i] $stackOverrides[$i] $true}
   }
   if($stackOverrides.Count -gt 0){
    $corePath='xl/worksheets/sheet4.xml'
    [xml]$coreSheet=Read-Part $corePath
    for($i=0;$i -lt [Math]::Min($stackOverrides.Count,$stackCells.Count);$i++){
     if($null -eq $stackOverrides[$i]){continue}
     if($i -ge 12){Set-Cell $coreSheet ('D'+($i+5)) $stackOverrides[$i] $true}
     if($stackOverrides[$i] -eq 0){Set-Cell $coreSheet ('L'+($i+5)) 0 $true}
    }
    Write-Part $corePath $coreSheet.OuterXml
   }
 }
 if($ellipseWidths.Count -gt 0){
  $corePath='xl/worksheets/sheet4.xml'
  [xml]$coreSheet=Read-Part $corePath
  for($i=12;$i -lt $widthCells.Count;$i++){
   $fallback=if($i -eq 12){1.5}elseif($i -eq 13){2}else{0}
   if($null -ne $stackOverrides -and $i -lt $stackOverrides.Count -and $null -ne $stackOverrides[$i]){
    $fallback=[double]$stackOverrides[$i]
   }
   $number=$fallback.ToString('G',[Globalization.CultureInfo]::InvariantCulture)
   Set-Formula $coreSheet ('D'+($i+5)) "IF(计算单!$ellipse,计算单!$($stackCells[$i]),$number)"
  }
  Write-Part $corePath $coreSheet.OuterXml
 }
 # Saved optimization candidates carry the enterprise limit used to size insulation.
 $enterpriseLimit=$specData.input.useEnterpriseLayerInsulationLimit
 if(($enterpriseLimit -is [bool]) -and $enterpriseLimit){
  $sheet.SelectSingleNode("//m:c[@r='X42']/m:f",$tapManager).InnerText='CEILING(2*Y9*AC4/(AC9*5300*X35),1)'
 }
 # L51 is a fixed default, even if a legacy caller includes a tuned cell value.
 Set-Cell $sheet 'L51' 6 $true
 if($specData.customInsulation){
  $mgr=[Xml.XmlNamespaceManager]::new($sheet.NameTable);$mgr.AddNamespace('m',$ns)
  foreach($address in @('X14','Z14')){$f=$sheet.SelectSingleNode("//m:c[@r='$address']/m:f",$mgr);$base=if($address -eq 'X14'){'X13'}else{'Z13'};$f.InnerText='IF(U14="自定义",'+$base+"+'导出说明'!`$B`$7,"+$f.InnerText+')'}
 }
 Set-Formula $sheet 'H16' 'Sheet1!I26'
 Set-Formula $sheet 'M16' 'Sheet1!T25'
 $computedStyle=$sheet.SelectSingleNode("//m:c[@r='J16']",$tapManager).GetAttribute('s')
 foreach($address in @('H16','M16')){
  $sheet.SelectSingleNode("//m:c[@r='$address']",$tapManager).SetAttribute('s',$computedStyle)
 }
 $computedStyle=$sheet.SelectSingleNode("//m:c[@r='J16']",$tapManager).GetAttribute('s')
 foreach($address in @('H16','M16')){
  $sheet.SelectSingleNode("//m:c[@r='$address']",$tapManager).SetAttribute('s',$computedStyle)
 }
 Write-Part 'xl/worksheets/sheet1.xml' $sheet.OuterXml
 [xml]$options=Read-Part 'xl/worksheets/sheet3.xml'
 foreach($p in $specData.controls.psobject.Properties){Set-Cell $options $p.Name $p.Value}
 if($specData.excelSteelGrades){
  $mgr=[Xml.XmlNamespaceManager]::new($options.NameTable);$mgr.AddNamespace('m',$ns)
  for($g=0;$g -lt $specData.excelSteelGrades.Count;$g++){
   $rowNumber=$g+2
   $address="I$rowNumber"
   $row=$options.SelectSingleNode("//m:row[@r='$rowNumber']",$mgr)
   if(!$row){
    $sheetData=$options.DocumentElement.SelectSingleNode('m:sheetData',$mgr)
    $row=$options.CreateElement('row',$ns);$row.SetAttribute('r',[string]$rowNumber)
    $following=$sheetData.SelectSingleNode("m:row[@r > $rowNumber]",$mgr)
    [void]$sheetData.InsertBefore($row,$following)
   }
   if(!$row.SelectSingleNode("m:c[@r='$address']",$mgr)){
    $cell=$options.CreateElement('c',$ns);$cell.SetAttribute('r',$address);[void]$row.AppendChild($cell)
   }
   Set-Cell $options $address $specData.excelSteelGrades[$g] $true
  }
  Set-Formula $options 'J17' 'IF(LEFT(G17,1)="B",MID(G17,2,2),LEFT(G17,2))/100'
  $steelDropdownRange='线圈型式!$I$2:$I$'+($specData.excelSteelGrades.Count+1)
 }
 if($specData.customInsulation){
  $mgr=[Xml.XmlNamespaceManager]::new($options.NameTable);$mgr.AddNamespace('m',$ns)
  $row=$options.SelectSingleNode("//m:row[@r='9']",$mgr);$c=$options.SelectSingleNode("//m:c[@r='W9']",$mgr)
  if(!$c){$c=$options.CreateElement('c',$ns);$c.SetAttribute('r','W9');[void]$row.AppendChild($c)}
  Set-Cell $options 'W9' '自定义' $true
 }
 foreach($row in $options.SelectNodes("//*[local-name()='row']")) {
  $ordered=@($row.ChildNodes | Sort-Object { $index=0;foreach($letter in ($_.GetAttribute('r') -replace '[0-9]','').ToCharArray()){$index=$index*26+[int]$letter-64};$index })
  foreach($cell in $ordered){[void]$row.AppendChild($cell)}
 }
 Write-Part 'xl/worksheets/sheet3.xml' $options.OuterXml
 foreach($name in @($zip.Entries | Where-Object {$_.FullName -like 'xl/ctrlProps/*.xml'} | ForEach-Object {$_.FullName})) {
  [xml]$control=Read-Part $name;$address=($control.DocumentElement.GetAttribute('fmlaLink') -split '!')[-1].Replace('$','')
  $selection=$specData.controls.psobject.Properties[$address]
  if($address -eq 'J2' -and $steelDropdownRange){$control.DocumentElement.SetAttribute('fmlaRange',$steelDropdownRange)}
  if($address -eq 'X2' -and $specData.customInsulation){$control.DocumentElement.SetAttribute('fmlaRange',('线圈型式!`$W`$2:`$W`$9').Replace('`',''))}
  if($selection){$control.DocumentElement.SetAttribute('sel',[string]$selection.Value);Write-Part $name $control.OuterXml}
 }
 foreach($name in @($zip.Entries | Where-Object {$_.FullName -like 'xl/drawings/*.vml'} | ForEach-Object {$_.FullName})) {
  [xml]$vml=Read-Part $name
  foreach($data in $vml.SelectNodes("//*[local-name()='ClientData']")) {
   $link=$data.SelectSingleNode("*[local-name()='FmlaLink']")
   if(!$link){continue};$address=($link.InnerText -split '!')[-1].Replace('$','')
   $selection=$specData.controls.psobject.Properties[$address]
   if($address -eq 'J2' -and $steelDropdownRange){
    $range=$data.SelectSingleNode("*[local-name()='FmlaRange']")
    if($range){$range.InnerText=$steelDropdownRange}
   }
   if($selection){$sel=$data.SelectSingleNode("*[local-name()='Sel']");if($sel){$sel.InnerText=[string]$selection.Value}}
  }
  if($specData.customInsulation){foreach($range in $vml.SelectNodes("//*[local-name()='FmlaRange']")){if($range.InnerText -match 'W\$?2:.*W\$?8'){$range.InnerText=$range.InnerText -replace 'W(\$?)8','W${1}9'}}}
  Write-Part $name $vml.OuterXml
 }
 # Add a human-readable comparison sheet without replacing calculation formulas.
 [xml]$info='<?xml version="1.0" encoding="utf-8"?><worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><cols><col min="1" max="1" width="32" customWidth="1"/><col min="2" max="2" width="100" customWidth="1"/></cols><sheetData/></worksheet>'
 $rows=@(@('导出说明','主表统一使用DEFAULT SB20默认公式，可修改下拉和实际设计输入。程序结果在本表供核对。'),@('查表数据说明',$specData.dataNote))
 foreach($p in $specData.engine.psobject.Properties){$rows+=,@($p.Name,[string]$p.Value)}
 $rows+=,@('自定义绝缘总增厚(mm)',[string]$specData.insulationIncrement)
 $rows+=,@('负分接档数',[string]$specData.tapMinusSteps)
 if($hasTrim){
  foreach($trim in $trimFields){$rows+=,@($trim.label,$trim.value)}
 }
 if($enterpriseGrades.Count -gt 0){
  while($rows.Count -lt 27){$rows+=,@('','')}
  $supplier=if($specData.input.useBaowuSteel){'宝武首'}else{'民营'}
  $rows+=,@('硅钢厂家（宝武首无系数时按民营）',$supplier)
 }
 while($rows.Count -lt 28){$rows+=,@('','')}
 $rows+=,@('五项主要材料合计（元）','')
 $rows+=,@('钢材、散热器、附件及其他材料（元）','')
 $rows+=,@('含附加材料的总计（元）','')
 $i=0
 foreach($pair in $rows){$i++;$row=$info.CreateElement('row',$ns);$row.SetAttribute('r',[string]$i);[void]$info.DocumentElement.LastChild.AppendChild($row);for($j=0;$j -lt 2;$j++){$cell=$info.CreateElement('c',$ns);$cell.SetAttribute('r',([string][char](65+$j))+$i);$cell.SetAttribute('t','inlineStr');$is=$info.CreateElement('is',$ns);$text=$info.CreateElement('t',$ns);$text.InnerText=[string]$pair[$j];[void]$is.AppendChild($text);[void]$cell.AppendChild($is);[void]$row.AppendChild($cell)}}
 Set-Formula $info 'B29' "'成本测算'!H14"
 Set-Formula $info 'B30' "SUM('成本测算'!H10:H13)"
 Set-Formula $info 'B31' 'SUM(B29:B30)'
 if($hasTrim){
  foreach($trim in $trimFields){
   Set-Cell $info ('B'+$trim.row) ([double]$trim.value).ToString('R',[Globalization.CultureInfo]::InvariantCulture) $true
  }
 }
 for($i=0;$i -lt $ellipseWidths.Count;$i++){
  $line=$ellipseWidths[$i]
  $rowNumber=$i+33
  $row=$info.CreateElement('row',$ns)
  $row.SetAttribute('r',[string]$rowNumber)
  [void]$info.DocumentElement.LastChild.AppendChild($row)
  for($column=0;$column -lt $line.Count;$column++){
   $numberCell=$info.CreateElement('c',$ns)
   $numberCell.SetAttribute('r',([string][char](67+$column))+$rowNumber)
   $numberValue=$info.CreateElement('v',$ns)
   $numberValue.InnerText=([double]$line[$column]).ToString('R',[Globalization.CultureInfo]::InvariantCulture)
   [void]$numberCell.AppendChild($numberValue)
   [void]$row.AppendChild($numberCell)
  }
 }
 foreach($curve in @(@{Key='losses';FirstRow=95},@{Key='magnetization';FirstRow=180})){
  $pointCount=0
  foreach($grade in $enterpriseGrades){$pointCount=[math]::Max($pointCount,$grade.Value.($curve.Key).Count)}
  for($i=0;$i -lt $pointCount;$i++){
  $rowNumber=$i+$curve.FirstRow
  $row=$info.CreateElement('row',$ns)
  $row.SetAttribute('r',[string]$rowNumber)
  [void]$info.DocumentElement.LastChild.AppendChild($row)
  for($g=0;$g -lt $enterpriseGrades.Count;$g++){
   $points=$enterpriseGrades[$g].Value.($curve.Key)
   if($i -ge $points.Count){continue}
   $numberCell=$info.CreateElement('c',$ns)
   $numberCell.SetAttribute('r',([string][char](67+$g))+$rowNumber)
   $numberValue=$info.CreateElement('v',$ns)
   $numberValue.InnerText=Excel-Number $points[$i]
   [void]$numberCell.AppendChild($numberValue)
   [void]$row.AppendChild($numberCell)
  }
  }
 }
 $processRows=@(@('轭片放大片宽(mm)',$yokeWidenTo),@('轭片放大级数',$yokeWidenStages))
 for($stage=0;$stage -lt 16;$stage++){
  $processRows+=,@("第$($stage+1)级轭阶梯外伸半宽(mm)，负数为自动",$yokeSteps[$stage])
 }
 for($i=0;$i -lt $processRows.Count;$i++){
  $rowNumber=$i+250
  $row=$info.CreateElement('row',$ns);$row.SetAttribute('r',[string]$rowNumber)
  [void]$info.DocumentElement.LastChild.AppendChild($row)
  foreach($column in @('A','B')){
   $cell=$info.CreateElement('c',$ns);$cell.SetAttribute('r',"$column$rowNumber");[void]$row.AppendChild($cell)
  }
  Set-Cell $info "A$rowNumber" $processRows[$i][0] $true
  Set-Cell $info "B$rowNumber" $processRows[$i][1] $true
 }
 if($enterpriseGrades.Count -gt 0){
  $validations=$info.CreateElement('dataValidations',$ns)
  $validations.SetAttribute('count','1')
  $validation=$info.CreateElement('dataValidation',$ns)
  $validation.SetAttribute('type','list')
  $validation.SetAttribute('showErrorMessage','1')
  $validation.SetAttribute('sqref','B28')
  $optionsFormula=$info.CreateElement('formula1',$ns)
  $optionsFormula.InnerText='"民营,宝武首"'
  [void]$validation.AppendChild($optionsFormula)
  [void]$validations.AppendChild($validation)
  [void]$info.DocumentElement.AppendChild($validations)
 }
 Write-Part 'xl/worksheets/exportInfo.xml' $info.OuterXml
 [xml]$book=Read-Part 'xl/workbook.xml';$new=$book.CreateElement('sheet',$ns);$new.SetAttribute('name','导出说明');$new.SetAttribute('sheetId','30');$attr=$book.CreateAttribute('r','id','http://schemas.openxmlformats.org/officeDocument/2006/relationships');$attr.Value='rIdExportInfo';[void]$new.Attributes.Append($attr);[void]$book.DocumentElement.SelectSingleNode("*[local-name()='sheets']").AppendChild($new);Write-Part 'xl/workbook.xml' $book.OuterXml
 [xml]$rels=Read-Part 'xl/_rels/workbook.xml.rels';$new=$rels.CreateElement('Relationship',$rels.DocumentElement.NamespaceURI);$new.SetAttribute('Id','rIdExportInfo');$new.SetAttribute('Type','http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet');$new.SetAttribute('Target','worksheets/exportInfo.xml');[void]$rels.DocumentElement.AppendChild($new);Write-Part 'xl/_rels/workbook.xml.rels' $rels.OuterXml
 [xml]$types=Read-Part '[Content_Types].xml';$new=$types.CreateElement('Override',$types.DocumentElement.NamespaceURI);$new.SetAttribute('PartName','/xl/worksheets/exportInfo.xml');$new.SetAttribute('ContentType','application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml');[void]$types.DocumentElement.AppendChild($new);$jsonType=$types.CreateElement('Default',$types.DocumentElement.NamespaceURI);$jsonType.SetAttribute('Extension','json');$jsonType.SetAttribute('ContentType','application/json');[void]$types.DocumentElement.AppendChild($jsonType);Write-Part '[Content_Types].xml' $types.OuterXml
 # Keep the input snapshot and engine values as explicit export evidence, not replacement formulas.
 Write-Part 'ztbld-export.json' ($specData | ConvertTo-Json -Depth 30)
} finally {$zip.Dispose()}
