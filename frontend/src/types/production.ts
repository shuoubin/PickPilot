export interface ProductionMetrics {
  release_count: number;
  failed_count: number;
  ng_back_count: number;
  oversize_back_count: number;
  rolling_back: number;
}

export interface HourlyProductionCount {
  time_ms: number;
  metrics: ProductionMetrics;
  hour_label?: string;
}

export interface ProductionCountResponse {
  total_metrics: ProductionMetrics;
  hourly_counts: HourlyProductionCount[];
}

export interface ProductionEfficiencyItem {
  start_time: string;
  end_time: string;
  release_count: number;
  efficiency: number;
}

export interface ProductionEfficiencyResponse {
  items: ProductionEfficiencyItem[];
}
