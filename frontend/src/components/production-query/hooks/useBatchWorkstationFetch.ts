import { useCallback, useEffect, useRef, useState } from "react";
import { message } from "antd";
import type { ActiveProductionQuery, WorkstationRef } from "../types";
import { getQueryDefinition } from "../queryDefinitions";

interface UseBatchWorkstationFetchOptions {
  activeQuery: ActiveProductionQuery | null;
  workstations: WorkstationRef[];
  onLoadingChange?: (loading: boolean) => void;
}

export function useBatchWorkstationFetch({
  activeQuery,
  workstations,
  onLoadingChange,
}: UseBatchWorkstationFetchOptions) {
  const definition = activeQuery
    ? getQueryDefinition(activeQuery.queryMode)
    : getQueryDefinition("count");

  const [rows, setRows] = useState<unknown[]>([]);
  const [summary, setSummary] = useState<unknown>(null);
  const [loading, setLoading] = useState(false);
  const [progress, setProgress] = useState(0);

  const onLoadingChangeRef = useRef(onLoadingChange);
  onLoadingChangeRef.current = onLoadingChange;

  const lastFetchedKeyRef = useRef<string | null>(null);

  const fetchData = useCallback(async () => {
    if (!activeQuery) return;

    if (!activeQuery.workstationIds.length) {
      message.warning("没有可查询的工位！");
      return;
    }

    const workstationMap = new Map(workstations.map((w) => [w.id, w.name]));

    try {
      setLoading(true);
      onLoadingChangeRef.current?.(true);
      setProgress(0);

      const result = await definition.fetch({
        workstationIds: activeQuery.workstationIds,
        workstationMap,
        startTimeMs: activeQuery.timeRange[0].valueOf(),
        endTimeMs: activeQuery.timeRange[1].valueOf(),
        efficiencySplit: activeQuery.efficiencySplit,
      });

      setRows(result.rows);
      setSummary(result.summary);
      setProgress(100);
      lastFetchedKeyRef.current = activeQuery.key;
      message.success(
        `成功查询 ${activeQuery.workstationIds.length} 个工位的数据！`,
      );
    } catch (error) {
      console.error("批量查询失败：", error);
      message.error("批量查询失败");
    } finally {
      setLoading(false);
      onLoadingChangeRef.current?.(false);
    }
  }, [activeQuery, workstations, definition]);

  useEffect(() => {
    if (!activeQuery) return;
    if (activeQuery.key === lastFetchedKeyRef.current) return;
    fetchData();
  }, [activeQuery, fetchData]);

  const reset = useCallback(() => {
    lastFetchedKeyRef.current = null;
    setRows([]);
    setSummary(null);
    setProgress(0);
    setLoading(false);
  }, []);

  return { rows, summary, loading, progress, definition, reset };
}
