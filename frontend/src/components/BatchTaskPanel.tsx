import React, { useMemo } from "react";
import { useQuery, useQueryClient } from "@tanstack/react-query";
import {
  CloudSyncOutlined,
  MoonOutlined,
  PauseCircleOutlined,
  PlayCircleOutlined,
  RedoOutlined,
  RobotOutlined,
  SunOutlined,
} from "@ant-design/icons";
import {
  Button,
  Collapse,
  Drawer,
  Empty,
  Popconfirm,
  Progress,
  Space,
  Table,
  Tag,
  Typography,
} from "antd";
import type { TableColumnsType } from "antd";
import { cancelBatchJob, getBatchJob } from "../api/batchApi";
import { queryKeys } from "../api/queryKeys";
import { useBatchTaskPanel } from "../context/BatchTaskPanelContext";
import { useApiMutation } from "../hooks/useApiMutation";
import { BATCH_TYPE_LABEL, isActiveJob } from "../types/batch";
import type {
  BatchItem,
  BatchItemState,
  BatchJobState,
  BatchJobSummary,
  BatchJobType,
} from "../types/batch";

const JOB_ICONS: Record<BatchJobType, React.ReactNode> = {
  container_start: <PlayCircleOutlined />,
  container_stop: <PauseCircleOutlined />,
  container_restart: <RedoOutlined />,
  necessi_update: <CloudSyncOutlined />,
  server_sleep: <MoonOutlined />,
  server_wake: <SunOutlined />,
  agent_update: <RobotOutlined />,
};

const JOB_STATE_TAGS: Record<BatchJobState, { color: string; label: string }> =
  {
    pending: { color: "default", label: "排队中" },
    running: { color: "processing", label: "执行中" },
    success: { color: "success", label: "成功" },
    partial: { color: "warning", label: "部分成功" },
    failed: { color: "error", label: "失败" },
    interrupted: { color: "error", label: "已中断" },
    cancelled: { color: "default", label: "已终止" },
  };

const ITEM_STATE_TAGS: Record<
  BatchItemState,
  { color: string; label: string }
> = {
  pending: { color: "default", label: "等待中" },
  running: { color: "processing", label: "执行中" },
  success: { color: "success", label: "成功" },
  partial: { color: "warning", label: "部分成功" },
  failed: { color: "error", label: "失败" },
};

function formatTime(ms: number | string): string {
  const value = typeof ms === "string" ? Number(ms) : ms;
  if (!value) {
    return "-";
  }
  return new Date(value).toLocaleString("zh-CN", { hour12: false });
}

function formatDuration(
  startedAt: number | string,
  finishedAt: number | string,
): string {
  const start = typeof startedAt === "string" ? Number(startedAt) : startedAt;
  const finish =
    typeof finishedAt === "string" ? Number(finishedAt) : finishedAt;
  if (!start || !finish || finish <= start) {
    return "-";
  }
  const seconds = Math.round((finish - start) / 1000);
  const mm = Math.floor(seconds / 60);
  const ss = seconds % 60;
  return `${mm}:${String(ss).padStart(2, "0")}`;
}

// 任务摘要文案：类型 · N 台/个 · 完成进度
function jobSummaryText(job: BatchJobSummary): string {
  const isServerOp =
    job.type === "server_sleep" ||
    job.type === "server_wake" ||
    job.type === "agent_update";
  const unit = isServerOp ? "台" : "个";
  return `${BATCH_TYPE_LABEL[job.type] ?? job.type} · ${job.total_count} ${unit} · ${
    job.success_count + job.failed_count
  }/${job.total_count} 完成`;
}

// 「终止」按钮：仅活跃且当前用户有权（can_cancel 由后端按请求者计算）
// 时显示；终止后失效列表与详情，任务数秒内结束
const CancelJobButton: React.FC<{ job: BatchJobSummary }> = ({ job }) => {
  const queryClient = useQueryClient();
  const cancelMutation = useApiMutation<{ message?: string }, void>({
    mutationFn: () => cancelBatchJob(job.job_id),
    successMessage: (response) => response.message || "任务已终止",
    errorPrefix: "终止任务失败",
    onSuccess: () => {
      void queryClient.invalidateQueries({ queryKey: queryKeys.batchJobs });
      void queryClient.invalidateQueries({
        queryKey: queryKeys.batchJob(job.job_id),
      });
    },
  });

  if (!job.can_cancel || !isActiveJob(job.state)) {
    return null;
  }
  return (
    <Popconfirm
      title="终止确认"
      description="确定终止该任务？正在执行的项将立即中止"
      okText="是"
      cancelText="否"
      onConfirm={() => cancelMutation.mutate()}
    >
      <Button size="small" danger loading={cancelMutation.isPending}>
        终止
      </Button>
    </Popconfirm>
  );
};

// 任务行展开体：详情按需拉取，任务活跃时 2s 轮询
const BatchJobItems: React.FC<{ job: BatchJobSummary }> = ({ job }) => {
  const detailQuery = useQuery({
    queryKey: queryKeys.batchJob(job.job_id),
    queryFn: () => getBatchJob(job.job_id),
    refetchInterval: (query) =>
      isActiveJob(query.state.data?.job.summary.state ?? job.state)
        ? 2000
        : false,
  });

  const columns: TableColumnsType<BatchItem> = [
    {
      title: "目标",
      key: "target",
      render: (_, item) => item.target_name || item.target_id,
    },
    {
      title: "状态",
      key: "state",
      width: 96,
      render: (_, item) => {
        const tag = ITEM_STATE_TAGS[item.state];
        return <Tag color={tag.color}>{tag.label}</Tag>;
      },
    },
    {
      title: "耗时",
      key: "duration",
      width: 72,
      render: (_, item) => formatDuration(item.started_at, item.finished_at),
    },
    {
      title: "结果",
      key: "message",
      render: (_, item) =>
        item.message ? (
          <Typography.Text
            type={item.state === "failed" ? "danger" : "secondary"}
            ellipsis={{ tooltip: item.message }}
            style={{ maxWidth: 220 }}
          >
            {item.message}
          </Typography.Text>
        ) : (
          "-"
        ),
    },
  ];

  if (detailQuery.isPending) {
    return <Typography.Text type="secondary">加载中...</Typography.Text>;
  }
  if (detailQuery.isError) {
    return (
      <Typography.Text type="danger">
        {detailQuery.error.message}
      </Typography.Text>
    );
  }
  return (
    <Table<BatchItem>
      size="small"
      rowKey={(item) => item.index}
      columns={columns}
      dataSource={detailQuery.data?.job.items ?? []}
      pagination={false}
    />
  );
};

// 右侧任务面板：每行一个批量任务（类型 + 进度 + 状态，可展开看逐项结果），
// 挂 AppLayout 跨页面存活；Header 开关按钮控制显示/隐藏
const BatchTaskPanel: React.FC = () => {
  const { open, setOpen, jobs, jobsError } = useBatchTaskPanel();

  const items = useMemo(
    () =>
      (jobs ?? []).map((job) => {
        const tag = JOB_STATE_TAGS[job.state];
        const done = job.success_count + job.failed_count;
        return {
          key: job.job_id,
          label: (
            <div
              style={{
                display: "flex",
                alignItems: "center",
                gap: 8,
                flexWrap: "wrap",
              }}
            >
              {JOB_ICONS[job.type]}
              <Typography.Text style={{ minWidth: 180 }}>
                {jobSummaryText(job)}
              </Typography.Text>
              <Progress
                style={{ width: 80 }}
                percent={
                  job.total_count > 0
                    ? Math.round((done / job.total_count) * 100)
                    : 0
                }
                size="small"
                showInfo={false}
              />
              <Tag color={tag.color}>{tag.label}</Tag>
            </div>
          ),
          extra: (
            <Space size="small">
              <Typography.Text type="secondary" style={{ fontSize: 12 }}>
                {job.creator_name} · {formatTime(job.created_at)}
              </Typography.Text>
              <CancelJobButton job={job} />
            </Space>
          ),
          children: <BatchJobItems job={job} />,
        };
      }),
    [jobs],
  );

  return (
    <Drawer
      title="批量任务"
      placement="right"
      width={460}
      mask={false}
      closable
      open={open}
      onClose={() => setOpen(false)}
    >
      {jobsError ? (
        <Typography.Text type="danger">
          加载批量任务失败：{jobsError.message}
        </Typography.Text>
      ) : items.length === 0 ? (
        <Empty
          description="暂无批量任务"
          image={Empty.PRESENTED_IMAGE_SIMPLE}
        />
      ) : (
        <Collapse ghost size="small" items={items} />
      )}
    </Drawer>
  );
};

export default BatchTaskPanel;
