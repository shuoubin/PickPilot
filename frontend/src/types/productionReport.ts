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
