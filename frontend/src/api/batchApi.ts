import type {
  GetBatchJobResponse,
  ListBatchJobsResponse,
  SubmitBatchAgentUpdateRequest,
  SubmitBatchContainerRequest,
  SubmitBatchNecessiUpdateRequest,
  SubmitBatchResponse,
  SubmitBatchServerRequest,
} from "../types/batch";
import { getJson, postJson } from "./client";

export const submitBatchContainer = (
  type: "start" | "stop" | "restart",
  request: SubmitBatchContainerRequest,
): Promise<SubmitBatchResponse> =>
  postJson(`/api/batch/container/${type}`, request, {
    fallbackMessage: "提交批量任务失败",
  });

export const submitBatchNecessiUpdate = (
  request: SubmitBatchNecessiUpdateRequest,
): Promise<SubmitBatchResponse> =>
  postJson("/api/batch/necessi/update", request, {
    fallbackMessage: "提交批量任务失败",
  });

export const submitBatchServerSleep = (
  request: SubmitBatchServerRequest,
): Promise<SubmitBatchResponse> =>
  postJson("/api/batch/server/sleep", request, {
    fallbackMessage: "提交批量任务失败",
  });

export const submitBatchServerWake = (
  request: SubmitBatchServerRequest,
): Promise<SubmitBatchResponse> =>
  postJson("/api/batch/server/wake", request, {
    fallbackMessage: "提交批量任务失败",
  });

export const submitBatchAgentUpdate = (
  request: SubmitBatchAgentUpdateRequest,
): Promise<SubmitBatchResponse> =>
  postJson("/api/batch/server/agent/update", request, {
    fallbackMessage: "提交批量任务失败",
  });

export const getBatchJobs = (
  pageSize = 50,
  pageOffset = 0,
): Promise<ListBatchJobsResponse> =>
  getJson(`/api/batch/jobs?page_size=${pageSize}&page_offset=${pageOffset}`, {
    fallbackMessage: "获取批量任务列表失败",
  });

export const getBatchJob = (jobId: string): Promise<GetBatchJobResponse> =>
  getJson(`/api/batch/jobs/${jobId}`, {
    fallbackMessage: "获取批量任务详情失败",
  });

export const cancelBatchJob = (jobId: string): Promise<{ message?: string }> =>
  postJson(
    `/api/batch/jobs/${jobId}/cancel`,
    {},
    {
      fallbackMessage: "终止任务失败",
    },
  );
