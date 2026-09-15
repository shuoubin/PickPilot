// 批量任务 HTTP 契约的前端类型（手写，对齐后端 batch_http.proto；
// int64 按既有惯例标注为 number | string）

export const BATCH_JOB_TYPES = [
  "container_start",
  "container_stop",
  "container_restart",
  "necessi_update",
  "server_sleep",
  "server_wake",
  "agent_update",
] as const;

export type BatchJobType = (typeof BATCH_JOB_TYPES)[number];

export const BATCH_TYPE_LABEL: Record<BatchJobType, string> = {
  container_start: "容器启动",
  container_stop: "容器停止",
  container_restart: "容器重启",
  necessi_update: "necessi 更新",
  server_sleep: "服务器休眠",
  server_wake: "服务器唤醒",
  agent_update: "Agent 更新",
};

export const BATCH_JOB_STATES = [
  "pending",
  "running",
  "success",
  "partial",
  "failed",
  "interrupted",
  "cancelled",
] as const;

export type BatchJobState = (typeof BATCH_JOB_STATES)[number];

export const BATCH_ITEM_STATES = [
  "pending",
  "running",
  "success",
  "partial",
  "failed",
] as const;

export type BatchItemState = (typeof BATCH_ITEM_STATES)[number];

/** 任务是否仍在执行（面板轮询开关用） */
export function isActiveJob(state: BatchJobState): boolean {
  return state === "pending" || state === "running";
}

export interface SubmitBatchResponse {
  job_id: string;
  accepted_count: number;
  rejected_count: number;
  message?: string;
}

export interface SubmitBatchContainerRequest {
  items: { workstation_id: string; container_id: string }[];
}

export interface SubmitBatchNecessiUpdateRequest {
  version: string;
  is_local: boolean;
  items: { workstation_id: string; server_id: string }[];
}

export interface SubmitBatchServerRequest {
  items: { server_id: string }[];
}

export interface SubmitBatchAgentUpdateRequest {
  version: string;
  use_local_image: boolean;
  /** 各服务器的启动配置不同，逐 item 携带（空列表 = 该服务器继承旧配置） */
  items: {
    server_id: string;
    env: string[];
    entrypoint: string[];
    volumes: string[];
  }[];
}

export interface BatchJobSummary {
  job_id: string;
  type: BatchJobType;
  state: BatchJobState;
  creator_name: string;
  created_at: number | string;
  finished_at: number | string;
  total_count: number;
  success_count: number;
  failed_count: number;
  /** 当前用户是否可终止该任务（后端按请求者计算） */
  can_cancel: boolean;
}

export interface BatchItem {
  index: number;
  target_id: string;
  target_name: string;
  container_id: string;
  state: BatchItemState;
  message: string;
  started_at: number | string;
  finished_at: number | string;
}

export interface BatchJobDetail {
  summary: BatchJobSummary;
  items: BatchItem[];
}

export interface ListBatchJobsResponse {
  jobs: BatchJobSummary[];
  total_count: number | string;
  message?: string;
}

export interface GetBatchJobResponse {
  job: BatchJobDetail;
  message?: string;
}
