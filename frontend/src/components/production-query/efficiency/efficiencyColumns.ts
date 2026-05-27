import type { ColumnsType } from "antd/es/table";
import type { EfficiencyRow } from "../types";
import { withWorkstationColumn } from "../utils/buildWorkstationColumn";

export const efficiencyDataColumns: ColumnsType<EfficiencyRow> = [
  {
    title: "起始时间",
    dataIndex: "start_time",
    key: "start_time",
    width: 120,
    align: "center",
  },
  {
    title: "截止时间",
    dataIndex: "end_time",
    key: "end_time",
    width: 120,
    align: "center",
  },
  {
    title: "供件量",
    dataIndex: "release_count",
    key: "release_count",
    width: 100,
    align: "center",
  },
  {
    title: "折算效率(件/小时)",
    dataIndex: "efficiency",
    key: "efficiency",
    width: 160,
    align: "center",
    render: (value: number) => (value != null ? value.toFixed(1) : "-"),
  },
];

export const getEfficiencyColumns = (
  rows: EfficiencyRow[],
): ColumnsType<EfficiencyRow> =>
  withWorkstationColumn(rows, efficiencyDataColumns);
