import type { WorkstationRef } from "./types";
import { useProductionQueryState } from "./hooks/useProductionQueryState";
import ProductionQueryToolbar from "./ProductionQueryToolbar";
import ProductionResultsModal from "./ProductionResultsModal";

interface ProductionQuerySectionProps {
  workstations: WorkstationRef[];
  selectedWorkstationIds: string[];
}

function ProductionQuerySection({
  workstations,
  selectedWorkstationIds,
}: ProductionQuerySectionProps) {
  const {
    timeRange,
    setTimeRange,
    efficiencySplit,
    setEfficiencySplit,
    resultsModalOpen,
    activeQuery,
    closeResults,
    queryLoading,
    setQueryLoading,
    handleQueryCount,
    handleQueryEfficiency,
  } = useProductionQueryState();

  return (
    <>
      <ProductionQueryToolbar
        timeRange={timeRange}
        onTimeRangeChange={setTimeRange}
        efficiencySplit={efficiencySplit}
        onEfficiencySplitChange={setEfficiencySplit}
        onQueryCount={() => handleQueryCount(selectedWorkstationIds)}
        onQueryEfficiency={() => handleQueryEfficiency(selectedWorkstationIds)}
        queryLoading={queryLoading}
      />
      <ProductionResultsModal
        open={resultsModalOpen}
        activeQuery={activeQuery}
        onClose={closeResults}
        workstations={workstations}
        onLoadingChange={setQueryLoading}
      />
    </>
  );
}

export default ProductionQuerySection;
