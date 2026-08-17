import React from "react";
import { Button, Empty, Popconfirm, Table } from "antd";
import type { TableColumnsType, TableProps } from "antd";
import { queryKeys } from "../api/queryKeys";
import { deleteWorkstation } from "../api/workstationApi";
import { useApiMutation } from "../hooks/useApiMutation";
import { orDash } from "../utils/format";
import type { WorkstationInfo } from "../types/workstation";

interface WorkstationTableProps {
  workstations: WorkstationInfo[];
  size?: TableProps<WorkstationInfo>["size"];
  showSiteAndVip?: boolean;
  canWrite?: boolean;
}

const WorkstationTable: React.FC<WorkstationTableProps> = ({
  workstations,
  size,
  showSiteAndVip = false,
  canWrite = false,
}) => {
  const columns: TableColumnsType<WorkstationInfo> = [
    { title: "名称", dataIndex: "name", key: "name" },
    ...(showSiteAndVip
      ? [
          {
            title: "场地名称",
            dataIndex: "site_name",
            key: "site_name",
            render: orDash,
          },
          { title: "VIP", dataIndex: "vip", key: "vip", render: orDash },
        ]
      : []),
    ...(canWrite
      ? [
          {
            title: "操作",
            key: "action",
            render: (_: unknown, record: WorkstationInfo) => (
              <DeleteWorkstationButton workstation={record} />
            ),
          },
        ]
      : []),
    {
      title: "描述",
      dataIndex: "description",
      key: "description",
      render: orDash,
    },
  ];

  if (workstations.length === 0) {
    return (
      <Empty description="暂无工位" image={Empty.PRESENTED_IMAGE_SIMPLE} />
    );
  }

  return (
    <Table<WorkstationInfo>
      rowKey={(e: WorkstationInfo) => e.workstation_id}
      columns={columns}
      dataSource={workstations}
      size={size}
      pagination={false}
    />
  );
};

const DeleteWorkstationButton = ({
  workstation,
}: {
  workstation: WorkstationInfo;
}) => {
  const deleteMutation = useApiMutation({
    mutationFn: deleteWorkstation,
    successMessage: (response) => response.message || "删除工位成功",
    // 409「工位下有容器，不允许删除」等后端消息原样透出
    errorPrefix: "删除工位失败",
    invalidateKeys: queryKeys.workstations,
  });

  return (
    <Popconfirm
      title="删除确认"
      description="确定要删除吗?"
      onConfirm={() =>
        deleteMutation.mutate({
          workstation_id: workstation.workstation_id,
          site_id: workstation.site_id,
          vip: workstation.vip,
        })
      }
      okText="是"
      cancelText="否"
    >
      <Button danger loading={deleteMutation.isPending}>
        删除工位
      </Button>
    </Popconfirm>
  );
};

export default WorkstationTable;
