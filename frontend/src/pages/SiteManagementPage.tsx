import React, { useState } from "react";
import {
  Button,
  Card,
  Form,
  Input,
  Modal,
  Popconfirm,
  Space,
  Switch,
  Table,
  Tag,
} from "antd";
import type { FormInstance, TableColumnsType } from "antd";
import { useQuery } from "@tanstack/react-query";
import { queryKeys } from "../api/queryKeys";
import { createSite, deleteSite, getSites, updateSite } from "../api/siteApi";
import ListErrorAlert from "../components/ListErrorAlert";
import { useAuth } from "../context/AuthContext";
import { useApiMutation } from "../hooks/useApiMutation";
import { orDash } from "../utils/format";
import type { SiteInfo } from "../types/site";

interface SiteFormValues {
  site_name: string;
  customer_id?: string;
  country?: string;
  region?: string;
  // 开关始终有值（初始 true）；兜底 ?? true 与后端缺省语义一致
  is_production?: boolean;
}

const toSiteRequest = (values: SiteFormValues) => ({
  site_name: values.site_name,
  customer_id: values.customer_id ?? "",
  country: values.country ?? "",
  region: values.region ?? "",
  is_production: values.is_production ?? true,
});

// 新建/编辑共用的场地表单弹窗
const SiteFormModal: React.FC<{
  title: string;
  open: boolean;
  form: FormInstance<SiteFormValues>;
  confirmLoading: boolean;
  onCancel: () => void;
  onOk: (values: SiteFormValues) => void;
}> = ({ title, open, form, confirmLoading, onCancel, onOk }) => (
  <Modal
    title={title}
    open={open}
    onCancel={onCancel}
    onOk={() => form.submit()}
    confirmLoading={confirmLoading}
  >
    <Form form={form} layout="vertical" onFinish={onOk}>
      <Form.Item
        label="场地名称"
        name="site_name"
        rules={[{ required: true, message: "请输入场地名称" }]}
      >
        <Input />
      </Form.Item>
      <Form.Item label="客户ID" name="customer_id">
        <Input />
      </Form.Item>
      <Form.Item label="国家" name="country">
        <Input />
      </Form.Item>
      <Form.Item label="地区" name="region">
        <Input />
      </Form.Item>
      <Form.Item
        label="环境类型（测试环境不上报告警）"
        name="is_production"
        valuePropName="checked"
        initialValue={true}
      >
        <Switch checkedChildren="生产" unCheckedChildren="测试" />
      </Form.Item>
    </Form>
  </Modal>
);

const SiteManagementPage: React.FC = () => {
  const { isAdmin } = useAuth();
  const [createOpen, setCreateOpen] = useState(false);
  const [editingSite, setEditingSite] = useState<SiteInfo | null>(null);
  const [createForm] = Form.useForm<SiteFormValues>();
  const [editForm] = Form.useForm<SiteFormValues>();

  const { data, isPending, error } = useQuery({
    queryKey: queryKeys.sites,
    queryFn: getSites,
  });

  const createMutation = useApiMutation({
    mutationFn: createSite,
    successMessage: "场地创建成功",
    invalidateKeys: [queryKeys.sites, queryKeys.users],
    onSuccess: () => {
      setCreateOpen(false);
      createForm.resetFields();
    },
  });

  const updateMutation = useApiMutation({
    mutationFn: updateSite,
    successMessage: "场地已更新",
    // 场地名改动后失效各列表缓存：servers/workstations/devices 的
    // site_name 由后端从 site_info join 填充，重新拉取即为最新值
    invalidateKeys: [
      queryKeys.sites,
      queryKeys.users,
      queryKeys.servers,
      queryKeys.workstations,
      queryKeys.devices,
    ],
    onSuccess: () => setEditingSite(null),
  });

  const deleteMutation = useApiMutation({
    mutationFn: deleteSite,
    successMessage: "场地已删除",
    invalidateKeys: queryKeys.sites,
  });

  // destroyOnClose 不清空表单实例的值，打开时显式初始化
  const openCreate = () => {
    createForm.resetFields();
    setCreateOpen(true);
  };

  const openEdit = (site: SiteInfo) => {
    // is_production 缺省（老数据/旧后端）按 true 显示
    editForm.setFieldsValue({
      ...site,
      is_production: site.is_production ?? true,
    });
    setEditingSite(site);
  };

  const columns: TableColumnsType<SiteInfo> = [
    { title: "场地名称", dataIndex: "site_name", key: "site_name" },
    { title: "客户ID", dataIndex: "customer_id", key: "customer_id" },
    { title: "国家", dataIndex: "country", key: "country" },
    { title: "地区", dataIndex: "region", key: "region" },
    {
      title: "环境类型",
      dataIndex: "is_production",
      key: "is_production",
      render: (isProduction: boolean | undefined) =>
        isProduction === false ? (
          <Tag>测试</Tag>
        ) : (
          <Tag color="green">生产</Tag>
        ),
    },
    {
      title: "更新时间",
      dataIndex: "updated_at",
      key: "updated_at",
      render: orDash,
    },
    ...(isAdmin
      ? [
          {
            title: "操作",
            key: "action",
            render: (_: unknown, record: SiteInfo) => (
              <Space>
                <Button size="small" onClick={() => openEdit(record)}>
                  编辑
                </Button>
                <Popconfirm
                  title="确认删除该场地？"
                  description="场地下存在用户/设备/服务器时无法删除"
                  onConfirm={() => deleteMutation.mutate({ id: record.id })}
                >
                  <Button
                    size="small"
                    danger
                    loading={deleteMutation.isPending}
                  >
                    删除
                  </Button>
                </Popconfirm>
              </Space>
            ),
          },
        ]
      : []),
  ];

  if (error) {
    return <ListErrorAlert prefix="加载场地列表失败" error={error} />;
  }

  return (
    <>
      <Card
        title="场地管理"
        extra={
          isAdmin ? (
            <Button type="primary" onClick={openCreate}>
              新建场地
            </Button>
          ) : undefined
        }
      >
        <Table<SiteInfo>
          rowKey="id"
          loading={isPending}
          columns={columns}
          dataSource={data?.sites ?? []}
          pagination={false}
        />
      </Card>

      <SiteFormModal
        title="新建场地"
        open={createOpen}
        form={createForm}
        confirmLoading={createMutation.isPending}
        onCancel={() => setCreateOpen(false)}
        onOk={(values) => createMutation.mutate(toSiteRequest(values))}
      />

      <SiteFormModal
        title={`编辑场地 - ${editingSite?.site_name ?? ""}`}
        open={editingSite != null}
        form={editForm}
        confirmLoading={updateMutation.isPending}
        onCancel={() => setEditingSite(null)}
        onOk={(values) => {
          if (editingSite) {
            updateMutation.mutate({
              id: editingSite.id,
              ...toSiteRequest(values),
            });
          }
        }}
      />
    </>
  );
};

export default SiteManagementPage;
