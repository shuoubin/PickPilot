import type { ProductionQueryDefinition, ProductionQueryMode } from "./types";
import { countQueryDefinition } from "./count/countQuery";
import { efficiencyQueryDefinition } from "./efficiency/efficiencyQuery";

export type AnyQueryDefinition = ProductionQueryDefinition;

export const queryDefinitions: Record<ProductionQueryMode, AnyQueryDefinition> =
  {
    count: countQueryDefinition,
    efficiency: efficiencyQueryDefinition,
  };

export function getQueryDefinition(
  mode: ProductionQueryMode,
): AnyQueryDefinition {
  return queryDefinitions[mode];
}
