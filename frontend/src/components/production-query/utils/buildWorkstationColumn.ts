import type { ColumnsType } from "antd/es/table";
import type { Key } from "antd/es/table/interface";
import type { WorkstationNamedRow } from "../types";

export function buildWorkstationColumn<TRow extends WorkstationNamedRow>(
  rows: TRow[],
): ColumnsType<TRow>[number] {
  const workstationNames = Array.from(
    new Set(rows.map((item) => item.workstation_name)),
  );

  return {
    title: "工位名称",
    dataIndex: "workstation_name",
    key: "workstation_name",
    width: 150,
    align: "center",
    filters:
      rows.length > 0
        ? workstationNames.map((name) => ({ text: name, value: name }))
        : [],
    onFilter: (value: Key | boolean, record: TRow) =>
      record.workstation_name === value,
  };
}

export function withWorkstationColumn<TRow extends WorkstationNamedRow>(
  rows: TRow[],
  baseColumns: ColumnsType<TRow>,
): ColumnsType<TRow> {
  return [buildWorkstationColumn(rows), ...baseColumns];
}
