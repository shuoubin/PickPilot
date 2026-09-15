import React, { useMemo, useState } from "react";
import { useQuery, useQueryClient } from "@tanstack/react-query";
import { getBatchJobs } from "../api/batchApi";
import { queryKeys } from "../api/queryKeys";
import { isActiveJob } from "../types/batch";
import {
  BatchTaskPanelContext,
  type BatchTaskPanelContextValue,
} from "./BatchTaskPanelContext";

// 任务面板单例上下文：列表查询 + 面板开关挂在 AppLayout 层，
// 任意页面提交批量任务后都可打开面板/刷新列表；有活跃任务时自动
// 轮询（2s），全部结束后停止
export const BatchTaskPanelProvider: React.FC<{
  children: React.ReactNode;
}> = ({ children }) => {
  const queryClient = useQueryClient();
  const [open, setOpen] = useState(false);

  const jobsQuery = useQuery({
    queryKey: queryKeys.batchJobs,
    queryFn: () => getBatchJobs(),
    refetchInterval: (query) =>
      open ||
      (query.state.data?.jobs.some((job) => isActiveJob(job.state)) ?? false)
        ? 2000
        : false,
  });

  const value = useMemo<BatchTaskPanelContextValue>(() => {
    const jobs = jobsQuery.data?.jobs ?? [];
    return {
      open,
      setOpen,
      openPanel: () => setOpen(true),
      jobs,
      jobsError: jobsQuery.error,
      activeCount: jobs.filter((job) => isActiveJob(job.state)).length,
      refresh: () => {
        void queryClient.invalidateQueries({ queryKey: queryKeys.batchJobs });
      },
    };
  }, [open, jobsQuery.data, jobsQuery.error, queryClient]);

  return (
    <BatchTaskPanelContext.Provider value={value}>
      {children}
    </BatchTaskPanelContext.Provider>
  );
};
