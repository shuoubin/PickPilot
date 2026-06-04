import ExcelJS from "exceljs";
import type { ProductionReportBundle } from "./buildReportData";
import { buildAllSheets } from "./buildExportSheets";
import {
  hourlyMaxHourlyCapacityCol,
  hourlyNumericCols,
  summaryMaxHourlyCapacityCol,
  summaryNumericCols,
} from "./reportMetrics";
import type {
  CellRange,
  SheetLayoutKind,
  SheetWithMerges,
} from "./sheetLayout";
import {
  HOURLY_MAX_HOURLY_CAPACITY_COL_WIDTH,
  HOURLY_METRIC_COL_WIDTH,
  HOURLY_TIME_COL_WIDTH,
  HOURLY_WORKSTATION_COL_WIDTH,
  PEAK_METRIC_COL_WIDTH,
  PEAK_TIME_COL_WIDTH,
  PEAK_WORKSTATION_COL_WIDTH,
  SUMMARY_DATE_COL_WIDTH,
  SUMMARY_MAX_HOURLY_CAPACITY_COL_WIDTH,
  SUMMARY_METRIC_COL_WIDTH,
} from "./sheetLayout";

const CENTER_ALIGNMENT: Partial<ExcelJS.Alignment> = {
  horizontal: "center",
  vertical: "middle",
};

const RIGHT_ALIGNMENT: Partial<ExcelJS.Alignment> = {
  horizontal: "right",
  vertical: "middle",
};

const PEAK_NUMERIC_COLS = [4, 5];

function toExcelRowCol(index: number): number {
  return index + 1;
}

function isMergeSlave(merges: CellRange[], row: number, col: number): boolean {
  for (const { s, e } of merges) {
    if (row >= s.r && row <= e.r && col >= s.c && col <= e.c) {
      if (row !== s.r || col !== s.c) {
        return true;
      }
    }
  }
  return false;
}

function applyMerges(worksheet: ExcelJS.Worksheet, merges: CellRange[]): void {
  for (const { s, e } of merges) {
    worksheet.mergeCells(
      toExcelRowCol(s.r),
      toExcelRowCol(s.c),
      toExcelRowCol(e.r),
      toExcelRowCol(e.c),
    );
  }
}

function applyMergeAlignments(
  worksheet: ExcelJS.Worksheet,
  merges: CellRange[],
): void {
  for (const { s } of merges) {
    worksheet.getCell(toExcelRowCol(s.r), toExcelRowCol(s.c)).alignment =
      CENTER_ALIGNMENT;
  }
}

function numericColsForLayout(layout: SheetLayoutKind): Set<number> {
  if (layout === "summary") {
    return new Set(summaryNumericCols());
  }
  if (layout === "hourly") {
    return new Set(hourlyNumericCols());
  }
  return new Set(PEAK_NUMERIC_COLS);
}

function applyCellAlignments(
  worksheet: ExcelJS.Worksheet,
  sheet: SheetWithMerges,
): void {
  const numericCols = numericColsForLayout(sheet.layout);

  for (let row = 0; row < sheet.data.length; row += 1) {
    const rowValues = sheet.data[row] ?? [];
    for (let col = 0; col < rowValues.length; col += 1) {
      if (isMergeSlave(sheet.merges, row, col)) {
        continue;
      }
      const excelCol = col + 1;
      worksheet.getCell(toExcelRowCol(row), excelCol).alignment =
        numericCols.has(excelCol) ? RIGHT_ALIGNMENT : CENTER_ALIGNMENT;
    }
  }

  applyMergeAlignments(worksheet, sheet.merges);
}

function applyColumnWidths(
  worksheet: ExcelJS.Worksheet,
  layout: SheetLayoutKind,
  columnCount: number,
): void {
  if (layout === "summary") {
    const maxHourlyCol = summaryMaxHourlyCapacityCol();
    worksheet.getColumn(1).width = SUMMARY_DATE_COL_WIDTH;
    for (let col = 2; col <= columnCount; col += 1) {
      worksheet.getColumn(col).width =
        col === maxHourlyCol
          ? SUMMARY_MAX_HOURLY_CAPACITY_COL_WIDTH
          : SUMMARY_METRIC_COL_WIDTH;
    }
    return;
  }

  if (layout === "peak") {
    worksheet.getColumn(1).width = PEAK_WORKSTATION_COL_WIDTH;
    worksheet.getColumn(2).width = PEAK_TIME_COL_WIDTH;
    worksheet.getColumn(3).width = PEAK_TIME_COL_WIDTH;
    for (let col = 4; col <= columnCount; col += 1) {
      worksheet.getColumn(col).width = PEAK_METRIC_COL_WIDTH;
    }
    return;
  }

  const maxHourlyCol = hourlyMaxHourlyCapacityCol();
  worksheet.getColumn(1).width = HOURLY_WORKSTATION_COL_WIDTH;
  worksheet.getColumn(2).width = HOURLY_TIME_COL_WIDTH;
  for (let col = 3; col <= columnCount; col += 1) {
    worksheet.getColumn(col).width =
      col === maxHourlyCol
        ? HOURLY_MAX_HOURLY_CAPACITY_COL_WIDTH
        : HOURLY_METRIC_COL_WIDTH;
  }
}

function downloadBlob(blob: Blob, filename: string): void {
  const url = URL.createObjectURL(blob);
  const link = document.createElement("a");
  link.href = url;
  link.download = filename;
  document.body.appendChild(link);
  link.click();
  document.body.removeChild(link);
  URL.revokeObjectURL(url);
}

export async function exportProductionReportExcel(
  bundle: ProductionReportBundle,
  filename: string,
): Promise<void> {
  const workbook = new ExcelJS.Workbook();

  for (const sheet of buildAllSheets(bundle)) {
    const worksheet = workbook.addWorksheet(sheet.name);
    worksheet.addRows(sheet.data);
    applyMerges(worksheet, sheet.merges);
    const columnCount = Math.max(...sheet.data.map((row) => row.length), 1);
    applyColumnWidths(worksheet, sheet.layout, columnCount);
    applyCellAlignments(worksheet, sheet);
  }

  const buffer = await workbook.xlsx.writeBuffer();
  downloadBlob(
    new Blob([buffer], {
      type: "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
    }),
    filename.endsWith(".xlsx") ? filename : `${filename}.xlsx`,
  );
}
