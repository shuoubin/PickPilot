import { useEffect, useMemo } from "react";
import { Button, Card, Modal, Progress } from "antd";
import { DownloadOutlined } from "@ant-design/icons";
import type { ActiveProductionQuery, WorkstationRef } from "./types";
import { EXPORT_FORMAT } from "./constants";
import { useBatchWorkstationFetch } from "./hooks/useBatchWorkstationFetch";
import { downloadCsv } from "./utils/csvExport";
import ProductionResultsTable from "./ProductionResultsTable";

interface ProductionResultsModalProps {
  open: boolean;
  activeQuery: ActiveProductionQuery | null;
  onClose: () => void;
  workstations: WorkstationRef[];
  onLoadingChange?: (loading: boolean) => void;
}

function ProductionResultsModal({
  open,
  activeQuery,
  onClose,
  workstations,
  onLoadingChange,
}: ProductionResultsModalProps) {
  const { rows, summary, loading, progress, definition, reset } =
    useBatchWorkstationFetch({
      activeQuery: open ? activeQuery : null,
      workstations,
      onLoadingChange,
    });

  useEffect(() => {
    if (!open) {
      reset();
    }
  }, [open, reset]);

  const workstationIds = activeQuery?.workstationIds ?? [];
  const timeRange = activeQuery?.timeRange;

  const columns = useMemo(
    () => definition.getColumns(rows),
    [definition, rows],
  );

  const handleExport = () => {
    if (rows.length === 0 || !timeRange) return;

    const startTimeStr = timeRange[0].format(EXPORT_FORMAT);
    const endTimeStr = timeRange[1].format(EXPORT_FORMAT);
    const workstationMap = new Map(workstations.map((w) => [w.id, w.name]));
    const nameParts = workstationIds.map((id) => workstationMap.get(id) ?? id);
    const filename = `${definition.exportConfig.filePrefix}数据_${nameParts.join("_")}_${startTimeStr}_${endTimeStr}.csv`;

    downloadCsv(
      filename,
      definition.exportConfig.headers,
      definition.exportConfig.toRows(rows),
    );
  };

  const handleClose = () => {
    onClose();
  };

  const SummaryComponent = definition.Summary;
  const showProgress = workstationIds.length > 1;

  return (
    <Modal
      title={
        activeQuery ? definition.modalTitle(workstationIds.length) : "查询结果"
      }
      open={open}
      onCancel={handleClose}
      width={workstationIds.length > 1 ? 1200 : 1000}
      footer={[
        <Button
          key="export"
          type="primary"
          icon={<DownloadOutlined />}
          onClick={handleExport}
          disabled={loading || rows.length === 0}
        >
          导出
        </Button>,
        <Button key="close" onClick={handleClose}>
          关闭
        </Button>,
      ]}
    >
      {showProgress && (
        <div style={{ minHeight: 32, marginBottom: 16 }}>
          {loading && (
            <Progress
              percent={progress}
              status="active"
              format={(percent) => `查询进度: ${percent}%`}
            />
          )}
        </div>
      )}

      <div style={{ minHeight: 52, marginBottom: 20 }}>
        {summary != null && (
          <Card bordered styles={{ body: { padding: "12px" } }}>
            <SummaryComponent summary={summary} />
          </Card>
        )}
      </div>

      <ProductionResultsTable
        rows={rows}
        columns={columns}
        loading={loading}
        rowKey={(row, index) => definition.rowKey(row, index ?? 0)}
        multiWorkstation={workstationIds.length > 1}
      />
    </Modal>
  );
}

export default ProductionResultsModal;
