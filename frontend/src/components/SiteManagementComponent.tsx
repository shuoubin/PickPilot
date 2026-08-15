"use client";
import React, { useEffect, useState } from "react";
import {
  Alert,
  Button,
  Form,
  Input,
  Modal,
  Popconfirm,
  Space,
  Table,
  message,
} from "antd";
import type { TableColumnsType } from "antd";
import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query";
import { queryKeys } from "../api/queryKeys";
import { createSite, deleteSite, getSites, updateSite } from "../api/siteApi";
import { useAuth } from "../context/AuthContext";
import type { SiteInfo } from "../types/site";

const SiteFormFields: React.FC = () => (
  <>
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
  </>
);

const SiteManagementComponent: React.FC = () => {
  const { isAdmin } = useAuth();
  const queryClient = useQueryClient();
  const [createOpen, setCreateOpen] = useState(false);
  const [editingSite, setEditingSite] = useState<SiteInfo | null>(null);
  const [createForm] = Form.useForm();
  const [editForm] = Form.useForm();

  const { data, isPending, error } = useQuery({
    queryKey: queryKeys.sites,
    queryFn: getSites,
  });

  useEffect(() => {
    if (editingSite) {
      editForm.setFieldsValue(editingSite);
    }
  }, [editingSite, editForm]);

  const createMutation = useMutation({
    mutationFn: createSite,
    onSuccess: () => {
      message.success("场地创建成功");
      setCreateOpen(false);
      createForm.resetFields();
      void queryClient.invalidateQueries({ queryKey: queryKeys.sites });
      void queryClient.invalidateQueries({ queryKey: queryKeys.users });
    },
    onError: (err: Error) => message.error(err.message),
  });

  const updateMutation = useMutation({
    mutationFn: updateSite,
    onSuccess: () => {
      message.success("场地已更新");
      setEditingSite(null);
      void queryClient.invalidateQueries({ queryKey: queryKeys.sites });
      void queryClient.invalidateQueries({ queryKey: queryKeys.users });
    },
    onError: (err: Error) => message.error(err.message),
  });

  const deleteMutation = useMutation({
    mutationFn: deleteSite,
    onSuccess: () => {
      message.success("场地已删除");
      void queryClient.invalidateQueries({ queryKey: queryKeys.sites });
    },
    onError: (err: Error) => message.error(err.message),
  });

  const columns: TableColumnsType<SiteInfo> = [
    { title: "场地名称", dataIndex: "site_name", key: "site_name" },
    { title: "客户ID", dataIndex: "customer_id", key: "customer_id" },
    { title: "国家", dataIndex: "country", key: "country" },
    { title: "地区", dataIndex: "region", key: "region" },
    {
      title: "更新时间",
      dataIndex: "updated_at",
      key: "updated_at",
      render: (value?: string) => value || "-",
    },
    ...(isAdmin
      ? [
          {
            title: "操作",
            key: "action",
            render: (_: unknown, record: SiteInfo) => (
              <Space>
                <Button size="small" onClick={() => setEditingSite(record)}>
                  编辑
                </Button>
                <Popconfirm
                  title="确认删除该场地？"
                  description="场地下存在用户时无法删除"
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
    return (
      <Alert
        type="error"
        showIcon
        message={"加载场地列表失败: " + error.message}
      />
    );
  }

  return (
    <>
      {isAdmin ? (
        <div style={{ marginBottom: 16 }}>
          <Button type="primary" onClick={() => setCreateOpen(true)}>
            新建场地
          </Button>
        </div>
      ) : null}
      <Table<SiteInfo>
        rowKey="id"
        loading={isPending}
        columns={columns}
        dataSource={data?.sites ?? []}
        pagination={false}
      />

      <Modal
        title="新建场地"
        open={createOpen}
        onCancel={() => setCreateOpen(false)}
        onOk={() => {
          createForm.submit();
        }}
        confirmLoading={createMutation.isPending}
        destroyOnClose
      >
        <Form
          form={createForm}
          layout="vertical"
          onFinish={(values) => {
            createMutation.mutate({
              site_name: values.site_name,
              customer_id: values.customer_id ?? "",
              country: values.country ?? "",
              region: values.region ?? "",
            });
          }}
        >
          <SiteFormFields />
        </Form>
      </Modal>

      <Modal
        title={`编辑场地 - ${editingSite?.site_name ?? ""}`}
        open={editingSite != null}
        onCancel={() => setEditingSite(null)}
        onOk={() => {
          editForm.submit();
        }}
        confirmLoading={updateMutation.isPending}
        destroyOnClose
      >
        <Form
          form={editForm}
          layout="vertical"
          onFinish={(values) => {
            if (!editingSite) {
              return;
            }
            updateMutation.mutate({
              id: editingSite.id,
              site_name: values.site_name,
              customer_id: values.customer_id ?? "",
              country: values.country ?? "",
              region: values.region ?? "",
            });
          }}
        >
          <SiteFormFields />
        </Form>
      </Modal>
    </>
  );
};

export default SiteManagementComponent;
