import { Select } from "antd";
import { useSiteOptions } from "../hooks/useSiteOptions";

interface SiteSelectProps {
  /** 显示 `${site_name} (${region || country || customer_id})`；默认只显示 site_name */
  withRegionDetail?: boolean;
  placeholder?: string;
  disabled?: boolean;
  /** antd Form.Item 通过 cloneElement 注入，需透传给内部 Select */
  value?: string;
  onChange?: (value: string) => void;
}

// 场地下拉（数据来自 react-query 的 sites 缓存，随 SiteManagementPage 失效刷新）。
// antd Form.Item 通过 cloneElement 向直接子组件注入 value/onChange，
// 包装组件必须显式透传，否则表单拿不到选中值。
export default function SiteSelect({
  withRegionDetail = false,
  placeholder,
  disabled = false,
  value,
  onChange,
}: SiteSelectProps) {
  const sites = useSiteOptions();
  return (
    <Select
      showSearch
      optionFilterProp="label"
      placeholder={placeholder}
      disabled={disabled}
      value={value}
      onChange={onChange}
      options={sites.map((site) => ({
        value: site.id,
        label: withRegionDetail
          ? `${site.site_name} (${site.region || site.country || site.customer_id})`
          : site.site_name,
      }))}
    />
  );
}
