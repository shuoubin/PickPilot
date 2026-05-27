import { useState } from "react";
import { message } from "antd";
import type { Dayjs } from "dayjs";
import dayjs from "dayjs";
import type { ActiveProductionQuery, ProductionQueryMode } from "../types";

function buildQueryKey(
  workstationIds: string[],
  timeRange: [Dayjs, Dayjs],
  queryMode: ProductionQueryMode,
  efficiencySplit: number,
): string {
  return JSON.stringify({
    ids: [...workstationIds].sort(),
    start: timeRange[0].valueOf(),
    end: timeRange[1].valueOf(),
    mode: queryMode,
    split: efficiencySplit,
  });
}

export function useProductionQueryState() {
  const [timeRange, setTimeRange] = useState<[Dayjs, Dayjs] | null>([
    dayjs().startOf("day"),
    dayjs(),
  ]);
  const [efficiencySplit, setEfficiencySplit] = useState<number>(5);
  const [resultsModalOpen, setResultsModalOpen] = useState(false);
  const [activeQuery, setActiveQuery] = useState<ActiveProductionQuery | null>(
    null,
  );
  const [queryLoading, setQueryLoading] = useState(false);

  const validateQueryParams = (selectedWorkstationIds: string[]): boolean => {
    if (selectedWorkstationIds.length === 0) {
      message.warning("请先在下方表格勾选至少一个工位！");
      return false;
    }
    if (!timeRange || !timeRange[0] || !timeRange[1]) {
      message.warning("请选择有效的开始和结束时间！");
      return false;
    }
    if (timeRange[0].isAfter(timeRange[1])) {
      message.warning("开始时间不能晚于结束时间！");
      return false;
    }
    return true;
  };

  const startQuery = (
    mode: ProductionQueryMode,
    selectedWorkstationIds: string[],
  ) => {
    if (!validateQueryParams(selectedWorkstationIds) || !timeRange) return;

    setActiveQuery({
      key: buildQueryKey(
        selectedWorkstationIds,
        timeRange,
        mode,
        efficiencySplit,
      ),
      workstationIds: selectedWorkstationIds,
      timeRange,
      queryMode: mode,
      efficiencySplit,
    });
    setResultsModalOpen(true);
  };

  const closeResults = () => {
    setResultsModalOpen(false);
    setActiveQuery(null);
  };

  return {
    timeRange,
    setTimeRange,
    efficiencySplit,
    setEfficiencySplit,
    resultsModalOpen,
    activeQuery,
    closeResults,
    queryLoading,
    setQueryLoading,
    handleQueryCount: (selectedWorkstationIds: string[]) =>
      startQuery("count", selectedWorkstationIds),
    handleQueryEfficiency: (selectedWorkstationIds: string[]) =>
      startQuery("efficiency", selectedWorkstationIds),
  };
}
