import ExcelJS from "exceljs";
import type { ProductionReportBundle } from "./buildReportData";
import { buildAllSheets } from "./buildExportSheets";
import type { CellRange, SheetLayoutKind } from "./sheetLayout";
import {
  HOURLY_METRIC_COL_WIDTH,
  HOURLY_TIME_COL_WIDTH,
  HOURLY_WORKSTATION_COL_WIDTH,
  SUMMARY_DATE_COL_WIDTH,
  SUMMARY_METRIC_COL_WIDTH,
} from "./sheetLayout";

const CENTER_ALIGNMENT: Partial<ExcelJS.Alignment> = {
  horizontal: "center",
  vertical: "middle",
};

function toExcelRowCol(index: number): number {
  return index + 1;
}

function applyMerges(worksheet: ExcelJS.Worksheet, merges: CellRange[]): void {
  for (const { s, e } of merges) {
    worksheet.mergeCells(
      toExcelRowCol(s.r),
      toExcelRowCol(s.c),
      toExcelRowCol(e.r),
      toExcelRowCol(e.c),
    );
    worksheet.getCell(toExcelRowCol(s.r), toExcelRowCol(s.c)).alignment =
      CENTER_ALIGNMENT;
  }
}

function applyColumnWidths(
  worksheet: ExcelJS.Worksheet,
  layout: SheetLayoutKind,
  columnCount: number,
): void {
  if (layout === "summary") {
    worksheet.getColumn(1).width = SUMMARY_DATE_COL_WIDTH;
    for (let col = 2; col <= columnCount; col += 1) {
      worksheet.getColumn(col).width = SUMMARY_METRIC_COL_WIDTH;
    }
    return;
  }

  worksheet.getColumn(1).width = HOURLY_WORKSTATION_COL_WIDTH;
  worksheet.getColumn(2).width = HOURLY_TIME_COL_WIDTH;
  for (let col = 3; col <= columnCount; col += 1) {
    worksheet.getColumn(col).width = HOURLY_METRIC_COL_WIDTH;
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
  }

  const buffer = await workbook.xlsx.writeBuffer();
  downloadBlob(
    new Blob([buffer], {
      type: "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
    }),
    filename.endsWith(".xlsx") ? filename : `${filename}.xlsx`,
  );
}
