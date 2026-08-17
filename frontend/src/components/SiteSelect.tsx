import { Select } from "antd";
import { useSiteOptions } from "../hooks/useSiteOptions";

interface SiteSelectProps {
  /** 显示 `${site_name} (${region || country || customer_id})`；默认只显示 site_name */
  withRegionDetail?: boolean;
  placeholder?: string;
  disabled?: boolean;
}

// 场地下拉（数据来自 react-query 的 sites 缓存，随 SiteManagementPage 失效刷新）。
// antd Form.Item 通过 context 注入 value/onChange。
export default function SiteSelect({
  withRegionDetail = false,
  placeholder,
  disabled = false,
}: SiteSelectProps) {
  const sites = useSiteOptions();
  return (
    <Select
      showSearch
      optionFilterProp="label"
      placeholder={placeholder}
      disabled={disabled}
      options={sites.map((site) => ({
        value: site.id,
        label: withRegionDetail
          ? `${site.site_name} (${site.region || site.country || site.customer_id})`
          : site.site_name,
      }))}
    />
  );
}
