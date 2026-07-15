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
