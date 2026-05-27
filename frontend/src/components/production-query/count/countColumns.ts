import type { ColumnsType } from "antd/es/table";
import type { CountRow } from "../types";
import { withWorkstationColumn } from "../utils/buildWorkstationColumn";

export const countDataColumns: ColumnsType<CountRow> = [
  {
    title: "供件时段",
    dataIndex: "hour",
    key: "hour",
    width: 120,
    align: "center",
  },
  {
    title: "供件量",
    dataIndex: "release_count",
    key: "release_count",
    width: 120,
    align: "center",
  },
  {
    title: "多件回退数",
    dataIndex: "ng_back_count",
    key: "ng_back_count",
    width: 140,
    align: "center",
  },
  {
    title: "超边回退数",
    dataIndex: "oversize_back_count",
    key: "oversize_back_count",
    width: 160,
    align: "center",
  },
  {
    title: "滚动回退数",
    dataIndex: "rolling_back",
    key: "rolling_back",
    width: 140,
    align: "center",
  },
  {
    title: "失败数",
    dataIndex: "failed_count",
    key: "failed_count",
    width: 120,
    align: "center",
  },
];

export const getCountColumns = (rows: CountRow[]): ColumnsType<CountRow> =>
  withWorkstationColumn(rows, countDataColumns);
