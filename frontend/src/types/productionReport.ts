export interface ProductionReportMetric {
  day: string;
  hour: string;
  result: string;
  count: number;
}

export interface ProductionReportsResponse {
  metrics: ProductionReportMetric[];
}

export interface QueryProductionReportsRequest {
  workstation_id: string;
  start_time: string;
  end_time: string;
}

export interface ProductionPeak {
  start_time: string;
  end_time: string;
  release_count: number;
  efficiency: number;
}

export interface ProductionPeakResponse {
  peak: ProductionPeak[];
}

export interface QueryProductionPeakRequest {
  workstation_id: string;
  start_time: string;
  end_time: string;
  peak_interval_minutes: number;
}
