export interface SiteInfo {
  id: string;
  customer_id: string;
  country: string;
  region: string;
  site_name: string;
  updated_at?: string;
  // 是否为生产环境：非生产场地的告警会被静默。老数据缺省按 true 处理
  is_production?: boolean;
}

export interface GetSiteResponse {
  sites: SiteInfo[];
}

export interface CreateSiteRequest {
  site_name: string;
  customer_id: string;
  country: string;
  region: string;
  // 缺省（未传）后端按 true 处理
  is_production?: boolean;
}

export interface CreateSiteResponse {
  id: string;
  message?: string;
}

export interface UpdateSiteRequest {
  id: string;
  site_name?: string;
  customer_id?: string;
  country?: string;
  region?: string;
  is_production?: boolean;
}

export interface UpdateSiteResponse {
  message?: string;
}

export interface DeleteSiteRequest {
  id: string;
}

export interface DeleteSiteResponse {
  message?: string;
}
