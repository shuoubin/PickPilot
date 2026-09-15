import React, { useState } from "react";
import {
  App,
  Badge,
  Button,
  Collapse,
  Empty,
  Popconfirm,
  Space,
  Table,
  Tooltip,
} from "antd";
import type { TableColumnsType, TableProps } from "antd";
import {
  removeContainer,
  restartContainer,
  startContainer,
  stopContainer,
} from "../api/containerApi";
import { queryKeys } from "../api/queryKeys";
import { deleteWorkstation } from "../api/workstationApi";
import { useApiMutation } from "../hooks/useApiMutation";
import {
  ContainerStatus,
  containerStatusLabel,
  hasContainer,
  isContainerRunning,
  isContainerRunningLike,
} from "../types/container";
import type {
  ContainerInfo,
  DefaultContainerRequest,
} from "../types/container";
import type { WorkstationInfo } from "../types/workstation";
import { formatProgressPercent, orDash } from "../utils/format";
import {
  extractVersionFromContainerName,
  findContainerForWorkstation,
} from "../utils/necessiContainerName";
import UpdateNecessiModal from "./UpdateNecessiModal";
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
  /** 工位所在服务器 id：提供时显示「更新 necessi 服务」入口（版本列表按服务器查询） */
  serverId?: string;
  size?: TableProps<WorkstationInfo>["size"];
  showSiteAndVip?: boolean;
  /** 写操作（更新/删除容器/删除工位），仅管理员 */
  canWrite?: boolean;
  /** 容器启停（启动/停止/重启），登录用户即可，含场地用户 */
  canControlContainers?: boolean;
  /** 分页配置；默认关闭（展开行内不启用） */
  pagination?: TableProps<WorkstationInfo>["pagination"];
  /** 批量选择（受控 rowSelection，选择状态由页面持有）；
   *  不传则无复选框（孤儿工位区等调用点零影响） */
  rowSelection?: TableProps<WorkstationInfo>["rowSelection"];
}

const WorkstationTable: React.FC<WorkstationTableProps> = ({
  workstations,
  containers,
  serverId,
  size,
  showSiteAndVip = false,
  canWrite = false,
  canControlContainers = false,
  pagination,
  rowSelection,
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
    {
      title: "镜像版本",
      key: "image_version",
      render: (_, record) => {
        const container = findContainerForWorkstation(containers, record.name);
        return container
          ? extractVersionFromContainerName(container.name) || "-"
          : "-";
      },
    },
    {
      title: "状态",
      key: "container_status",
      render: (_, record) => {
        const container = findContainerForWorkstation(containers, record.name);
        if (!hasContainer(container)) {
          return "-";
        }
        // 绿色仅 RUNNING/HEALTHY；UNHEALTHY（running 但健康检查失败）与
        // 其余非运行态显示红色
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
      // 与服务器表格 CPU 列同款排版：仅进度条；无数据（非运行态/采集失败/
      // 无容器）显示 "-"
      title: "CPU使用率",
      key: "container_cpu",
      render: (_, record) => {
        const container = findContainerForWorkstation(containers, record.name);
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
        const container = findContainerForWorkstation(containers, record.name);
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
    ...(canWrite || canControlContainers
      ? [
          {
            title: "操作",
            key: "action",
            render: (_: unknown, record: WorkstationInfo) => {
              const container = findContainerForWorkstation(
                containers,
                record.name,
              );
              return (
                <WorkstationRowActions
                  workstation={record}
                  container={container}
                  serverId={serverId}
                  canWrite={canWrite}
                  canControlContainers={canControlContainers}
                />
              );
            },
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
      pagination={pagination ?? false}
      rowSelection={rowSelection}
    />
  );
};

const UpdateNecessiButton = ({
  workstation,
  serverId,
  container,
  disabled,
}: {
  workstation: WorkstationInfo;
  serverId: string;
  container?: ContainerInfo;
  /** 容器运行中或容器操作进行中时置灰（与旧 develop 分支行为一致） */
  disabled?: boolean;
}) => {
  const { message } = App.useApp();
  const [open, setOpen] = useState(false);
  const isRunning =
    hasContainer(container) && isContainerRunning(container.status);
  return (
    <>
      <Tooltip title={isRunning ? "容器正在运行，请先停止后再更新" : undefined}>
        {/* Tooltip 对 disabled 按钮不生效，需包裹一层 span */}
        <span>
          <Button
            type="link"
            onClick={() => {
              if (isRunning) {
                message.warning("容器正在运行，请先停止后再更新");
                return;
              }
              setOpen(true);
            }}
            disabled={disabled}
          >
            更新
          </Button>
        </span>
      </Tooltip>
      <UpdateNecessiModal
        open={open}
        onClose={() => setOpen(false)}
        workstation={workstation}
        serverId={serverId}
        container={container}
      />
    </>
  );
};

// 行内操作组（样式与行为对齐旧 develop 分支 WorkstationActionButtons）：
// 容器按钮组（启动 primary / 停止·重启 link）+ 更新（link，运行中置灰）+
// 「危险操作」折叠区（删除容器、删除工位）。
// 容器命令按工位 id 路由（后端下发到托管该工位的 agent），
// 孤儿工位（无 serverId）不显示容器操作入口
const WorkstationRowActions = ({
  workstation,
  container,
  serverId,
  canWrite,
  canControlContainers,
}: {
  workstation: WorkstationInfo;
  container?: ContainerInfo;
  serverId?: string;
  canWrite: boolean;
  canControlContainers: boolean;
}) => {
  const startMutation = useApiMutation({
    mutationFn: startContainer,
    successMessage: "启动容器成功",
    errorPrefix: "启动容器失败",
  });
  const stopMutation = useApiMutation({
    mutationFn: stopContainer,
    successMessage: "停止容器成功",
    errorPrefix: "停止容器失败",
  });
  const restartMutation = useApiMutation({
    mutationFn: restartContainer,
    successMessage: "重启容器成功",
    errorPrefix: "重启容器失败",
  });
  const removeMutation = useApiMutation({
    mutationFn: removeContainer,
    successMessage: "删除容器成功",
    errorPrefix: "删除容器失败",
  });

  const canOperateContainer = serverId != null && hasContainer(container);
  const isRunning = canOperateContainer && isContainerRunning(container.status);
  const containerPending =
    startMutation.isPending ||
    stopMutation.isPending ||
    restartMutation.isPending ||
    removeMutation.isPending;

  const request: DefaultContainerRequest = {
    container_id: container?.name ?? "",
    workstation_id: workstation.workstation_id,
  };

  return (
    <Space>
      {canControlContainers && canOperateContainer ? (
        <>
          <Button
            type="primary"
            loading={containerPending}
            onClick={() => startMutation.mutate(request)}
          >
            启动
          </Button>
          <Popconfirm
            title="停止确认"
            description="即将停止容器，请再次确认现场已停线，是否继续？"
            okText="是"
            cancelText="否"
            onConfirm={() => stopMutation.mutate(request)}
          >
            <Button type="link" loading={containerPending}>
              停止
            </Button>
          </Popconfirm>
          <Popconfirm
            title="重启确认"
            description="即将重启容器，请再次确认现场已停线，是否继续？"
            okText="是"
            cancelText="否"
            onConfirm={() => restartMutation.mutate(request)}
          >
            <Button type="link" loading={containerPending}>
              重启
            </Button>
          </Popconfirm>
        </>
      ) : null}
      {canWrite && serverId ? (
        <UpdateNecessiButton
          workstation={workstation}
          serverId={serverId}
          container={container}
          disabled={containerPending || isRunning}
        />
      ) : null}
      {canWrite ? (
        <Collapse
          ghost
          bordered={false}
          size="small"
          defaultActiveKey={[]}
          items={[
            {
              key: "danger",
              label: "危险操作",
              children: (
                <Space direction="vertical" size="small">
                  {canOperateContainer ? (
                    <Popconfirm
                      title="删除确认"
                      description="确定要删除容器吗?"
                      okText="是"
                      cancelText="否"
                      onConfirm={() => removeMutation.mutate(request)}
                    >
                      <Button danger loading={containerPending}>
                        删除容器
                      </Button>
                    </Popconfirm>
                  ) : null}
                  <DeleteWorkstationButton workstation={workstation} />
                </Space>
              ),
            },
          ]}
        />
      ) : null}
    </Space>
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
