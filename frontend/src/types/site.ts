export interface SiteInfo {
  id: string;
  customer_id: string;
  country: string;
  region: string;
  site_name: string;
  updated_at?: string;
}

export interface GetSiteResponse {
  sites: SiteInfo[];
}

export interface CreateSiteRequest {
  site_name: string;
  customer_id: string;
  country: string;
  region: string;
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
