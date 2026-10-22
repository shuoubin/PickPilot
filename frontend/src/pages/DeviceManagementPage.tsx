import React, { useState } from "react";
import {
  Button,
  Card,
  Form,
  Input,
  Modal,
  Popconfirm,
  Select,
  Space,
  Table,
  Tag,
} from "antd";
import type { FormInstance, TableColumnsType } from "antd";
import { useQuery } from "@tanstack/react-query";
import { queryKeys } from "../api/queryKeys";
import {
  createDevice,
  deleteDevice,
  getDevices,
  updateDevice,
} from "../api/deviceApi";
import ListErrorAlert from "../components/ListErrorAlert";
import SiteSelect from "../components/SiteSelect";
import { useAuth } from "../context/AuthContext";
import { useApiMutation } from "../hooks/useApiMutation";
import { orDash } from "../utils/format";
import { DeviceType, deviceTypeLabel, type DeviceInfo } from "../types/device";

interface DeviceFormValues {
  device_name: string;
  device_type: DeviceType;
  site_id?: string;
  // 服务器设备：ek_pub + ek_pub_sha（表单里按类型条件渲染）
  ek_pub?: string;
  ek_pub_sha?: string;
  // 机械臂设备：necessi_fanuc_id
  necessi_fanuc_id?: string;
}

// 按表单里的设备类型组装请求：只携带该类型需要的字段
// （类型切换时后端会清掉旧类型的字段，见 README-device-manager.md §3.2）
const toDeviceRequest = (values: DeviceFormValues) => {
  const base = {
    device_name: values.device_name,
    device_type: values.device_type,
    site_id: values.site_id ?? "",
  };
  if (values.device_type === DeviceType.SERVER) {
    return {
      ...base,
      ek_pub: values.ek_pub ?? "",
      ek_pub_sha: values.ek_pub_sha ?? "",
    };
  }
  return { ...base, necessi_fanuc_id: values.necessi_fanuc_id ?? "" };
};

// 新建/编辑共用的设备表单弹窗（服务器与机械臂的字段随类型切换）
const DeviceFormModal: React.FC<{
  title: string;
  open: boolean;
  form: FormInstance<DeviceFormValues>;
  confirmLoading: boolean;
  onCancel: () => void;
  onOk: (values: DeviceFormValues) => void;
}> = ({ title, open, form, confirmLoading, onCancel, onOk }) => {
  const deviceType = Form.useWatch("device_type", form);
  const isServer = deviceType === DeviceType.SERVER;
  return (
    <Modal
      title={title}
      open={open}
      onCancel={onCancel}
      onOk={() => form.submit()}
      confirmLoading={confirmLoading}
    >
      <Form form={form} layout="vertical" onFinish={onOk}>
        <Form.Item
          label="设备名称"
          name="device_name"
          rules={[{ required: true, message: "请输入设备名称" }]}
        >
          <Input />
        </Form.Item>
        <Form.Item
          label="设备类型"
          name="device_type"
          rules={[{ required: true, message: "请选择设备类型" }]}
          initialValue={DeviceType.SERVER}
        >
          <Select
            options={[
              { value: DeviceType.NECESSI_ARM, label: "机械臂" },
              { value: DeviceType.SERVER, label: "服务器" },
            ]}
          />
        </Form.Item>
        <Form.Item
          label="所属场地"
          name="site_id"
          rules={[{ required: true, message: "请选择场地" }]}
        >
          <SiteSelect />
        </Form.Item>
        {isServer ? (
          <>
            <Form.Item
              label="ek_pub（base64 的 SPKI DER）"
              name="ek_pub"
              rules={[{ required: true, message: "请输入 ek_pub" }]}
            >
              <Input.TextArea
                rows={3}
                placeholder="ekauth_cli identity 输出的 ek.pub（base64）"
              />
            </Form.Item>
            <Form.Item
              label="ek_pub_sha"
              name="ek_pub_sha"
              rules={[{ required: true, message: "请输入 ek_pub_sha" }]}
            >
              <Input placeholder="sha256(ek.pub)，十六进制，录入核对值" />
            </Form.Item>
          </>
        ) : (
          <Form.Item
            label="Controller ID"
            name="necessi_fanuc_id"
            rules={[{ required: true, message: "请输入 Controller ID" }]}
          >
            <Input placeholder="机械臂出厂序列号（ekauth_cli necessi_id 获取）" />
          </Form.Item>
        )}
      </Form>
    </Modal>
  );
};

const DeviceManagementPage: React.FC = () => {
  const { user } = useAuth();
  const [createOpen, setCreateOpen] = useState(false);
  const [editingDevice, setEditingDevice] = useState<DeviceInfo | null>(null);
  const [createForm] = Form.useForm<DeviceFormValues>();
  const [editForm] = Form.useForm<DeviceFormValues>();

  const { data, isPending, error } = useQuery({
    queryKey: queryKeys.devices,
    queryFn: getDevices,
  });

  const createMutation = useApiMutation({
    mutationFn: createDevice,
    successMessage: "设备创建成功",
    invalidateKeys: [queryKeys.devices],
    onSuccess: () => {
      setCreateOpen(false);
      createForm.resetFields();
    },
  });

  const updateMutation = useApiMutation({
    mutationFn: updateDevice,
    successMessage: "设备已更新",
    invalidateKeys: [queryKeys.devices],
    onSuccess: () => setEditingDevice(null),
  });

  const deleteMutation = useApiMutation({
    mutationFn: deleteDevice,
    successMessage: "设备已删除",
    invalidateKeys: [queryKeys.devices],
  });

  // destroyOnClose 不清空表单实例的值，打开时显式初始化
  const openCreate = () => {
    createForm.resetFields();
    // 场地用户默认选中自己的场地（下拉里也只有自己场地）
    if (user?.site_id) {
      createForm.setFieldsValue({ site_id: user.site_id });
    }
    setCreateOpen(true);
  };

  const openEdit = (device: DeviceInfo) => {
    editForm.setFieldsValue({
      ...device,
      device_type: device.device_type,
      site_id: device.site_id,
    });
    setEditingDevice(device);
  };

  const columns: TableColumnsType<DeviceInfo> = [
    { title: "设备名称", dataIndex: "device_name", key: "device_name" },
    {
      title: "设备类型",
      dataIndex: "device_type",
      key: "device_type",
      render: (deviceType: DeviceType) =>
        deviceType === DeviceType.NECESSI_ARM ? (
          <Tag>机械臂</Tag>
        ) : (
          <Tag color="blue">服务器</Tag>
        ),
    },
    {
      title: "所属场地",
      dataIndex: "site_name",
      key: "site_name",
      render: orDash,
    },
    {
      title: "更新时间",
      dataIndex: "updated_at",
      key: "updated_at",
      render: orDash,
    },
    {
      title: "操作",
      key: "action",
      render: (_: unknown, record: DeviceInfo) => (
        <Space>
          <Button size="small" onClick={() => openEdit(record)}>
            编辑
          </Button>
          <Popconfirm
            title="确认删除该设备？"
            onConfirm={() => deleteMutation.mutate({ id: record.id })}
          >
            <Button size="small" danger loading={deleteMutation.isPending}>
              删除
            </Button>
          </Popconfirm>
        </Space>
      ),
    },
  ];

  if (error) {
    return <ListErrorAlert prefix="加载设备列表失败" error={error} />;
  }

  return (
    <>
      <Card
        title={`设备管理（${data?.devices.length ?? 0}）`}
        extra={
          <Button type="primary" onClick={openCreate}>
            新增设备
          </Button>
        }
      >
        <Table<DeviceInfo>
          rowKey="id"
          loading={isPending}
          columns={columns}
          dataSource={data?.devices ?? []}
          pagination={false}
        />
      </Card>

      <DeviceFormModal
        title="新增设备"
        open={createOpen}
        form={createForm}
        confirmLoading={createMutation.isPending}
        onCancel={() => setCreateOpen(false)}
        onOk={(values) => createMutation.mutate(toDeviceRequest(values))}
      />

      <DeviceFormModal
        title={`编辑设备 - ${editingDevice?.device_name ?? ""}（${editingDevice ? deviceTypeLabel(editingDevice.device_type) : ""}）`}
        open={editingDevice != null}
        form={editForm}
        confirmLoading={updateMutation.isPending}
        onCancel={() => setEditingDevice(null)}
        onOk={(values) => {
          if (editingDevice) {
            updateMutation.mutate({
              id: editingDevice.id,
              ...toDeviceRequest(values),
            });
          }
        }}
      />
    </>
  );
};

export default DeviceManagementPage;
