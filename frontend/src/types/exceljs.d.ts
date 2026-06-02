declare module "exceljs" {
  export interface Alignment {
    horizontal?: "left" | "center" | "right";
    vertical?: "top" | "middle" | "bottom";
  }

  export class Workbook {
    addWorksheet(name: string): Worksheet;
    xlsx: {
      writeBuffer(): Promise<ArrayBuffer>;
    };
  }

  export class Column {
    width?: number;
  }

  export class Worksheet {
    addRows(rows: (string | number)[][]): void;
    mergeCells(top: number, left: number, bottom: number, right: number): void;
    getCell(row: number, col: number): { alignment?: Partial<Alignment> };
    getColumn(col: number): Column;
  }
}

export {};
