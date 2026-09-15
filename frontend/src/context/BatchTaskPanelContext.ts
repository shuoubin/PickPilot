import { createContext, useContext } from "react";
import type { BatchJobSummary } from "../types/batch";

export interface BatchTaskPanelContextValue {
  open: boolean;
  setOpen: (open: boolean) => void;
  /** 提交成功后打开面板 */
  openPanel: () => void;
  jobs: BatchJobSummary[] | undefined;
  jobsError: Error | null;
  /** pending + running 任务数（Header Badge 用） */
  activeCount: number;
  /** 提交成功后立即失效刷新 */
  refresh: () => void;
}

export const BatchTaskPanelContext =
  createContext<BatchTaskPanelContextValue | null>(null);

export const useBatchTaskPanel = (): BatchTaskPanelContextValue => {
  const context = useContext(BatchTaskPanelContext);
  if (!context) {
    throw new Error("useBatchTaskPanel必须在BatchTaskPanelProvider内使用");
  }
  return context;
};
