import type { WorkstationRef } from "./types";
import { useProductionExport } from "./hooks/useProductionExport";
import ProductionExportToolbar from "./ProductionExportToolbar";

interface ProductionExportSectionProps {
  workstations: WorkstationRef[];
  selectedWorkstationIds: string[];
}

function ProductionExportSection({
  workstations,
  selectedWorkstationIds,
}: ProductionExportSectionProps) {
  const {
    timeRange,
    setTimeRange,
    peakIntervalMinutes,
    setPeakIntervalMinutes,
    exporting,
    exportExcel,
  } = useProductionExport();

  return (
    <ProductionExportToolbar
      timeRange={timeRange}
      onTimeRangeChange={setTimeRange}
      peakIntervalMinutes={peakIntervalMinutes}
      onPeakIntervalChange={setPeakIntervalMinutes}
      onExportExcel={() => exportExcel(workstations, selectedWorkstationIds)}
      exporting={exporting}
    />
  );
}

export default ProductionExportSection;
