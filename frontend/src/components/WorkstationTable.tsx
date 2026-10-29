import React, { useMemo } from "react";
import { Badge, Empty, Table } from "antd";
import type { TableColumnsType, TableProps } from "antd";
import {
  ContainerStatus,
  containerStatusLabel,
  hasContainer,
  isContainerRunningLike,
} from "../types/container";
import type { ContainerInfo } from "../types/container";
import type { WorkstationInfo } from "../types/workstation";
import { formatProgressPercent, orDash } from "../utils/format";
import {
  extractVersionFromContainerName,
  indexContainersByWorkstation,
} from "../utils/necessiContainerName";
import IdHintCell from "./IdHintCell";
import UsageProgress, { PercentBar } from "./UsageProgress";

/** 资源用量可用：容器存在、运行态且采集成功（内存 limit>0）；
 *  非运行态/采集失败（发布 0）或无容器时不展示资源列 */
function hasContainerUsage(
  container?: ContainerInfo,
): container is ContainerInfo {
  if (!hasContainer(container)) {
    return false;
  }
  return (
    isContainerRunningLike(container.status) &&
    (container.memoryLimitBytes ?? 0) > 0
  );
}

interface WorkstationTableProps {
  workstations: WorkstationInfo[];
  /** MQTT report/containers 上报的容器列表；未提供时容器列显示 "-" */
  containers?: ContainerInfo[];
  size?: TableProps<WorkstationInfo>["size"];
  showSiteAndVip?: boolean;
  /** 分页配置；默认关闭（展开行内不启用） */
  pagination?: TableProps<WorkstationInfo>["pagination"];
  /** 批量选择（受控 rowSelection，选择状态由页面持有）；
   *  不传则无复选框（孤儿工位区等调用点零影响） */
  rowSelection?: TableProps<WorkstationInfo>["rowSelection"];
}

// 工位只读表：启停/删除等统一走页面顶部 BatchActionToolbar，勾选后操作
const WorkstationTable: React.FC<WorkstationTableProps> = ({
  workstations,
  containers,
  size,
  showSiteAndVip = false,
  pagination,
  rowSelection,
}) => {
  // 容器按工位名建索引：每容器解析一次，列渲染查表 O(1)
  const containerByWorkstation = useMemo(
    () => indexContainersByWorkstation(containers),
    [containers],
  );

  const columns: TableColumnsType<WorkstationInfo> = [
    {
      title: "名称",
      dataIndex: "name",
      key: "name",
      render: (name: string, record) => (
        <IdHintCell field="workstation_id" value={record.workstation_id}>
          {name}
        </IdHintCell>
      ),
    },
    ...(showSiteAndVip
      ? [
          {
            title: "场地名称",
            dataIndex: "site_name",
            key: "site_name",
            render: (siteName: string | undefined, record: WorkstationInfo) => (
              <IdHintCell field="site_id" value={record.site_id}>
                {orDash(siteName)}
              </IdHintCell>
            ),
          },
          { title: "VIP", dataIndex: "vip", key: "vip", render: orDash },
        ]
      : []),
    {
      title: "镜像版本",
      key: "image_version",
      render: (_, record) => {
        const container = containerByWorkstation.get(record.name);
        if (container) {
          return extractVersionFromContainerName(container.name) || "-";
        }
        return record.last_version || "-";
      },
    },
    {
      title: "状态",
      key: "container_status",
      render: (_, record) => {
        const container = containerByWorkstation.get(record.name);
        if (!hasContainer(container)) {
          return "-";
        }
        const ok =
          container.status === ContainerStatus.RUNNING ||
          container.status === ContainerStatus.HEALTHY;
        return (
          <Badge
            status={ok ? "success" : "error"}
            text={containerStatusLabel(container.status)}
          />
        );
      },
    },
    {
      title: "CPU使用率",
      key: "container_cpu",
      render: (_, record) => {
        const container = containerByWorkstation.get(record.name);
        if (!hasContainerUsage(container)) {
          return "-";
        }
        return (
          <PercentBar
            percent={formatProgressPercent((container.cpuPercent ?? 0) / 100)}
          />
        );
      },
    },
    {
      title: "内存使用率",
      key: "container_memory",
      render: (_, record) => {
        const container = containerByWorkstation.get(record.name);
        if (!hasContainerUsage(container)) {
          return "-";
        }
        return (
          <UsageProgress
            used={container.memoryUsedBytes}
            total={container.memoryLimitBytes}
          />
        );
      },
    },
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
      pagination={pagination ?? false}
      rowSelection={rowSelection}
    />
  );
};

export default WorkstationTable;
