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
  const { timeRange, setTimeRange, exporting, exportExcel } =
    useProductionExport();

  return (
    <ProductionExportToolbar
      timeRange={timeRange}
      onTimeRangeChange={setTimeRange}
      onExportExcel={() => exportExcel(workstations, selectedWorkstationIds)}
      exporting={exporting}
    />
  );
}

export default ProductionExportSection;
