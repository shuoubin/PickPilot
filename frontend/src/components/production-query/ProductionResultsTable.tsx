import { Table } from "antd";
import type { ColumnsType } from "antd/es/table";

interface ProductionResultsTableProps {
  rows: unknown[];
  columns: ColumnsType<unknown>;
  loading: boolean;
  rowKey: (row: unknown, index?: number) => string;
  multiWorkstation: boolean;
}

function ProductionResultsTable({
  rows,
  columns,
  loading,
  rowKey,
  multiWorkstation,
}: ProductionResultsTableProps) {
  return (
    <Table
      columns={columns}
      dataSource={rows}
      loading={loading}
      bordered
      pagination={
        multiWorkstation
          ? {
              pageSize: 50,
              showSizeChanger: true,
              showTotal: (total) => `共 ${total} 条记录`,
            }
          : false
      }
      scroll={{ x: "max-content", y: 350 }}
      locale={{ emptyText: "暂无生产数据" }}
      size="middle"
      rowKey={rowKey}
    />
  );
}

export default ProductionResultsTable;
